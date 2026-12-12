/* DeskHop, GPL-3.0-only. Replay decoded input with a stub clock and queues. */
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define DH_MX_MASTER_3S
#include "packet.h"
#include "mx_receiver.h"
#include "screen.h"

enum { NUM_SCREENS = 2, MACOS = 2, WINDOWS = 3, LINUX = 1,
       KEYBOARD_MODIFIER_LEFTCTRL = 1, KEYBOARD_MODIFIER_LEFTGUI = 8,
       HID_KEY_D = 7, HID_KEY_TAB = 43, HID_KEY_ARROW_RIGHT = 79,
       HID_KEY_ARROW_LEFT, HID_KEY_ARROW_DOWN, HID_KEY_ARROW_UP };
typedef struct { int32_t move_x, move_y, wheel, pan, buttons; } mouse_values_t;
typedef struct { uint8_t modifier, reserved, keycode[6]; } hid_keyboard_report_t;
typedef struct {
    unsigned count;
    hid_keyboard_report_t buf[KBD_QUEUE_LENGTH];
} queue_t;
typedef struct {
    uint8_t active_output, board_role, mouse_buttons;
    bool tud_connected, gaming_mode, config_mode_active, reboot_requested;
    struct { output_t output[2]; } config;
    queue_t kbd_queue;
    uint64_t last_activity[2];
    hid_keyboard_report_t physical;
} device_t;

static device_t global_state;
static uint64_t now;
static uart_packet_t remote;
static int sent;

static uint64_t time_us_64(void) { return now; }
static unsigned queue_get_level(queue_t *q) { return q->count; }
static void queue_try_add(queue_t *q, hid_keyboard_report_t *r) {
    assert(q->count < KBD_QUEUE_LENGTH);
    q->buf[q->count++] = *r;
}
static void combine_kbd_states(device_t *state, hid_keyboard_report_t *r) {
    *r = state->physical;
}
static void queue_packet(uint8_t *data, enum packet_type_e type, int length) {
    assert(length == 3 && type == MX_GESTURE_MSG);
    memcpy(remote.data, data, length);
    remote.type = type;
    sent++;
}

/* Replay a complete exchange through both firmware modules, including the
   first raw sample that some 3S firmware sends before any real movement. */
enum { HID_REPORT_TYPE_OUTPUT = 2 };
static uint8_t request[20];
static bool tuh_vid_pid_get(uint8_t addr, uint16_t *vid, uint16_t *pid) {
    *vid = 0x046d;
    *pid = 0xc548;
    return addr == 2;
}
static bool tuh_hid_set_report(uint8_t addr, uint8_t itf, uint8_t id, uint8_t type,
                               void *payload, uint16_t len) {
    assert(addr == 2 && itf == 3 && id == 17 && type == 2 && len == 20);
    memcpy(request, payload, len);
    return true;
}
#define MX_RECEIVER_TEST
#include "../src/mx_receiver.c"
#define MX_GESTURE_TEST
#include "../src/mx_gesture.c"

static device_t *s = &global_state;
static void start(int os) {
    mx_gesture_cancel();
    *s = (device_t){.tud_connected = true};
    s->config.output[0].os = os;
    s->config.output[1].os = MACOS;
    sent = 0;
    mx_gesture_button(2, true);
}
static void release(void) { mx_gesture_button(2, false); }
static void pair(int mod, int key) {
    hid_keyboard_report_t empty = {0};
    assert(s->kbd_queue.count == 2);
    assert(s->kbd_queue.buf[0].modifier == mod && s->kbd_queue.buf[0].keycode[0] == key);
    assert(!memcmp(&s->kbd_queue.buf[1], &empty, sizeof(empty)));
    assert(!memcmp(&s->physical, &empty, sizeof(empty)));
}
static void replay_swipe(void) {
    *s = (device_t){.tud_connected = true};
    s->config.output[0].os = MACOS;
    const uint8_t desc[] = {0x06, 0, 0xff, 0x09, 2, 0x85, 0x11};
    mx_receiver_mount(2, 3, desc, sizeof(desc));
    now += 100000;
    for (unsigned n = 0; n < 4; n++) {
        mx_receiver_task();
        uint8_t response[20] = {0};
        memcpy(response, request, 4);
        assert(response[0] == 0x11 && response[1] == 1);
        switch (n) {
            case 0: response[4] = 3; break;
            case 1: response[11] = 0xb0; response[12] = 0x34; break;
            case 2: response[4] = 9; break;
            case 3: response[5] = 0xc3; response[6] = 0x11; break;
        }
        tuh_hid_set_report_complete_cb(2, 3, 17, 2, 20);
        assert(mx_receiver_report(2, 3, response, 20));
    }
    uint8_t thumb[20] = {17, 1, 9, 0, 0, 0xc3};
    uint8_t motion[20] = {17, 1, 9, 16, 0x7f, 0xff};
    assert(mx_receiver_report(2, 3, thumb, 20));
    assert(mx_receiver_report(2, 3, motion, 20));
    assert(!s->kbd_queue.count);
    motion[4] = 0xff;
    motion[5] = 0xa0;
    assert(mx_receiver_report(2, 3, motion, 20));
    thumb[5] = 0;
    assert(mx_receiver_report(2, 3, thumb, 20));
    pair(1, HID_KEY_ARROW_RIGHT); // Raw X = -96 drags the desktop left.
    mx_receiver_unmount(2, 3);
}
int main(void) {
    replay_swipe();
    start(MACOS);
    mx_gesture_raw(2, -3, 2);
    release();
    pair(1, HID_KEY_ARROW_UP);
    const int vectors[][3] = {
        {-80, 0, HID_KEY_ARROW_RIGHT}, {80, 0, HID_KEY_ARROW_LEFT},
        {0, -80, HID_KEY_ARROW_DOWN}, {0, 80, HID_KEY_ARROW_UP},
    };
    for (unsigned i = 0; i < 4; i++) {
        start(MACOS);
        mouse_values_t m = {.move_x = 1000, .move_y = -60};
        mx_gesture_motion(3, &m);
        assert(m.move_x == 1000 && m.move_y == -60);
        mx_gesture_motion(2, &m);
        assert(!m.move_x && !m.move_y);
        mx_gesture_raw(3, 100, 0);
        assert(!s->kbd_queue.count);
        for (int n = 0; n < 2; n++)
            mx_gesture_raw(2, vectors[i][0] / 2, vectors[i][1] / 2);
        mx_gesture_raw(2, INT16_MIN, INT16_MAX);
        release();
        release();
        pair(1, vectors[i][2]);
    }
    start(WINDOWS);
    mx_gesture_raw(2, -100, 5);
    release();
    pair(9, HID_KEY_ARROW_LEFT);
    start(WINDOWS);
    mx_gesture_raw(2, 100, 5);
    release();
    pair(9, HID_KEY_ARROW_RIGHT);
    start(WINDOWS);
    release();
    pair(8, HID_KEY_TAB);
    start(MACOS);
    s->gaming_mode = true;
    mouse_values_t relative = {.move_x = -100, .move_y = 4};
    mx_gesture_motion(2, &relative);
    mx_gesture_raw(2, -100, 4);
    release();
    assert(relative.move_x == -100 && relative.move_y == 4);
    assert(!s->kbd_queue.count && !sent);
    start(LINUX);
    mx_gesture_raw(2, 100, 0);
    release();
    assert(!s->kbd_queue.count);

    start(MACOS);
    mx_gesture_raw(2, 150, -150);
    mx_gesture_raw(2, -150, 150);
    release();
    assert(!s->kbd_queue.count);
    start(MACOS);
    now += MX_TAP_MS * 1000 + 1;
    release();
    assert(!s->kbd_queue.count);
    start(MACOS);
    now += MX_HOLD_MS * 1000;
    mouse_values_t m = {.move_x = 100};
    mx_gesture_motion(2, &m);
    release();
    assert(m.move_x == 100 && !s->kbd_queue.count);

    for (int i = 0; i < 5; i++) {
        start(MACOS);
        mouse_values_t input[] = {{.pan = -1}, {.wheel = 1}, {.buttons = 4},
                                  {.buttons = 8}, {.buttons = 16}};
        m = input[i];
        mx_gesture_motion(2, &m);
        release();
        assert(!memcmp(&m, &input[i], sizeof(m)) && !s->kbd_queue.count);
    }
    for (int i = 0; i < 10; i++) {
        start(MACOS);
        switch (i) {
            case 0: s->mouse_buttons = 1; break;
            case 1: s->gaming_mode = true; break;
            case 2: s->config_mode_active = true; break;
            case 3: s->active_output = 1; break;
            case 4: s->config.output[0].os = WINDOWS; break;
            case 5: s->physical.modifier = 2; break;
            case 6: s->physical.keycode[0] = 4; break;
            case 7: s->tud_connected = false; break;
            case 8: mx_gesture_cancel(); break;
            case 9: s->reboot_requested = true; break;
        }
        release();
        assert(!s->kbd_queue.count && !sent);
    }

    start(MACOS);
    s->kbd_queue.count = KBD_QUEUE_LENGTH - 1;
    release();
    assert(s->kbd_queue.count == KBD_QUEUE_LENGTH - 1);

    start(MACOS);
    s->board_role = 1;
    mx_gesture_raw(2, 90, -1);
    release();
    assert(sent == 1 && !s->kbd_queue.count);
    mx_gesture_receive(&remote, s); // Wrong board
    s->board_role = 0;
    s->active_output = 1;
    mx_gesture_receive(&remote, s); // Output changed
    s->active_output = 0;
    s->physical.keycode[2] = 5;
    mx_gesture_receive(&remote, s); // Physical keyboard on receiving board
    s->physical.keycode[2] = 0;
    remote.data[0] = 255;
    mx_gesture_receive(&remote, s);
    assert(!s->kbd_queue.count);
    remote.data[0] = MX_RIGHT;
    mx_gesture_receive(&remote, s);
    pair(1, HID_KEY_ARROW_LEFT); // Remote right drag reveals the left Space.
    puts("MX gestures, cancellation, key pairs, passthrough and board routing OK");
}

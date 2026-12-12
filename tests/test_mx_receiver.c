/* Host-only HID++ replay. No USB or Pico hardware required. GPL-3.0-only. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "mx_receiver.h"

enum { ADDR = 2, HIDPP = 3, HID_REPORT_TYPE_OUTPUT = 2 };
static uint64_t now;
static uint16_t vid = 0x046d, pid = 0xc548;
static uint8_t *pending;
static unsigned sends, presses, releases, deltas;
static bool refuse, held, active = true;
bool mx_gesture_profile_active(void) { return active; }

static uint64_t time_us_64(void) { return now; }

static bool tuh_vid_pid_get(uint8_t addr, uint16_t *vendor, uint16_t *product) {
    assert(addr == ADDR);
    *vendor = vid;
    *product = pid;
    return true;
}

static bool tuh_hid_set_report(uint8_t addr, uint8_t instance, uint8_t id, uint8_t type,
                               void *data, uint16_t len) {
    assert(addr == ADDR && instance == HIDPP && id == 0x11 && type == HID_REPORT_TYPE_OUTPUT);
    assert(len == 20 && !pending);
    sends++;
    if (refuse)
        return false;
    pending = data;
    return true;
}

void mx_gesture_raw(uint8_t addr, int16_t dx, int16_t dy) {
    assert(addr == ADDR && held && dx == -257 && dy == 513);
    deltas++;
}

void mx_gesture_cancel(void) { held = false; }
void mx_gesture_button(uint8_t addr, bool pressed) {
    assert(addr == ADDR && held != pressed);
    held = pressed;
    if (pressed)
        presses++;
    else
        releases++;
}

#define MX_RECEIVER_TEST
#include "../src/mx_receiver.c"

static void advance(uint64_t us) {
    now += us;
    mx_receiver_task();
}

static void complete(uint16_t len) {
    assert(pending);
    pending = NULL;
    tuh_hid_set_report_complete_cb(ADDR, HIDPP, 0x11, HID_REPORT_TYPE_OUTPUT, len);
}

static void reply(uint8_t index, uint16_t model) {
    uint8_t r[20] = {0};
    memcpy(r, pending, 4);
    r[4] = index;
    r[11] = model >> 8;
    r[12] = model;
    complete(20);
    assert(mx_receiver_report(ADDR, HIDPP, r, sizeof(r)));
    advance(0);
}

static void discover(uint8_t slot) {
    assert(pending && pending[1] == slot && !pending[2] && pending[4] == 0 && pending[5] == 3);
    uint8_t old[20] = {0};
    memcpy(old, pending, 4);
    old[4] = 6;
    reply(6, 0);
    assert(pending && pending[2] == 6 && (pending[3] >> 4) == 0);
    reply(0, 0xb034);
    assert(pending && !pending[2] && pending[4] == 0x1b && pending[5] == 4);

    /* The response to the previous root lookup is stale. */
    assert(mx_receiver_report(ADDR, HIDPP, old, sizeof(old)));
    assert(mx.waiting);
    reply(13, 0);
    assert(pending && pending[1] == slot && pending[2] == 13 && pending[3] >> 4 == 3);
    assert(!pending[4] && pending[5] == 0xc3 && pending[6] == (active ? 0x33 : 0x22));
    for (int i = 7; i < 20; i++)
        assert(!pending[i]);
}

int main(void) {
    const uint8_t desc[] = {0x06, 0, 0xff, 0x09, 1, 0x85, 0x10, 0x09, 2, 0x85, 0x11};
    vid = 0x1234;
    mx_receiver_mount(ADDR, HIDPP, desc, sizeof(desc));
    vid = 0x046d;
    pid = 0xc52b;
    mx_receiver_mount(ADDR, HIDPP, desc, sizeof(desc));
    pid = 0xc548;
    mx_receiver_mount(ADDR, 2, desc, 7);
    mx_receiver_mount(ADDR, HIDPP, NULL, 0);
    advance(1000000);
    assert(!sends);

    mx_receiver_mount(ADDR, HIDPP, desc, sizeof(desc));
    mx_receiver_mount(ADDR, 2, desc, 7);
    refuse = true;
    advance(100000);
    assert(sends == 1 && !pending);
    refuse = false;
    advance(RETRY_US);
    assert(pending && pending[1] == 1);

    /* Control transfer failed. Then a long wait for TinyUSB to release the buffer. */
    complete(0);
    advance(100000);
    assert(pending && pending[1] == 1);
    uint8_t original[20];
    memcpy(original, pending, sizeof(original));
    tuh_hid_set_report_complete_cb(ADDR, 0, 0, HID_REPORT_TYPE_OUTPUT, 1);
    advance(REPLY_US + 1);
    assert(sends == 3 && !memcmp(original, pending, sizeof(original)));
    complete(20);
    advance(0);
    advance(RETRY_US);

    /* Slot 2 absent, 3 a different mouse, 4 a 3S, 5 another 3S. */
    assert(pending && pending[1] == 2);
    uint8_t error[] = {0x10, 2, 0x8f, pending[2], pending[3], 8, 0};
    complete(20);
    assert(mx_receiver_report(ADDR, HIDPP, error, sizeof(error)));
    advance(RETRY_US);
    assert(pending && pending[1] == 3);
    reply(2, 0);
    reply(0, 0xb037);
    advance(RETRY_US);
    discover(4);
    uint8_t event[20] = {0x11, 4, 13, 0, 0, 0xc3};
    assert(mx_receiver_report(ADDR, HIDPP, event, sizeof(event)));
    assert(!presses);
    uint8_t ack[20];
    memcpy(ack, pending, 20);
    ack[5] = 0xc4; /* Wrong CID: cannot arm gestures. */
    complete(20);
    assert(mx_receiver_report(ADDR, HIDPP, ack, sizeof(ack)));
    assert(mx_receiver_report(ADDR, HIDPP, event, sizeof(event)));
    assert(!presses);
    advance(RETRY_US);
    discover(5);
    memcpy(ack, pending, 20);
    /* Interrupt reply precedes control completion. */
    assert(mx_receiver_report(ADDR, HIDPP, ack, sizeof(ack)));
    advance(1);
    complete(20);
    assert(mx.phase == READY);
    assert(!mx_receiver_report(1, HIDPP, event, sizeof(event)));
    assert(!mx_receiver_report(ADDR, 1, event, sizeof(event)));
    assert(mx_receiver_report(ADDR, HIDPP, event, sizeof(event)));
    assert(!presses);
    event[1] = 5;
    event[5] = 0xc4;
    assert(mx_receiver_report(ADDR, HIDPP, event, sizeof(event)));
    assert(!presses);
    event[11] = 0xc3;
    for (int len = 0; len < 20; len++)
        mx_receiver_report(ADDR, HIDPP, event, len);
    assert(!presses);
    for (int i = 0; i < 2; i++)
        assert(mx_receiver_report(ADDR, HIDPP, event, sizeof(event)));
    assert(presses == 1 && held);
    uint8_t motion[20] = {0x11, 5, 13, 0x10, 0x80, 0, 0x71, 3};
    assert(mx_receiver_report(ADDR, HIDPP, motion, sizeof(motion)));
    assert(!deltas);
    memcpy(motion + 4, (uint8_t[]){0xfe, 0xff, 2, 1}, 4);
    assert(mx_receiver_report(ADDR, HIDPP, motion, sizeof(motion)));
    assert(deltas == 1);
    event[11] = 0;
    assert(mx_receiver_report(ADDR, HIDPP, event, sizeof(event)));
    assert(releases == 1 && !held);
    assert(mx_receiver_report(ADDR, HIDPP, motion, sizeof(motion)));
    assert(deltas == 1);

    /* Idle alone doesn't wake the mouse. New activity rechecks identity. */
    advance(IDLE_US + 1);
    assert(!pending);
    assert(!mx_receiver_report(ADDR, 1, event, sizeof(event)));
    advance(0);
    assert(!pending); /* A keyboard report is not a mouse wake. */
    mx_receiver_mouse_input(ADDR);
    advance(0);
    discover(5);
    memcpy(ack, pending, 20);
    complete(20);
    assert(mx_receiver_report(ADDR, HIDPP, ack, sizeof(ack)));
    active = false;
    advance(0);
    discover(5);
    memcpy(ack, pending, 20);
    complete(20);
    assert(mx_receiver_report(ADDR, HIDPP, ack, sizeof(ack)));
    assert(!mx.diverted);
    event[5] = 0xc3;
    assert(mx_receiver_report(ADDR, HIDPP, event, sizeof(event)));
    assert(!held);
    active = true;
    advance(0);
    discover(5);
    memcpy(ack, pending, 20);
    complete(20);
    assert(mx_receiver_report(ADDR, HIDPP, ack, sizeof(ack)));
    assert(mx.diverted);
    assert(mx_receiver_report(ADDR, HIDPP, event, sizeof(event)));
    assert(held);
    uint8_t sleep[] = {0x10, 5, 0x41, 0x10, 0x42, 0x34, 0xb0};
    assert(mx_receiver_report(ADDR, 2, sleep, sizeof(sleep)));
    advance(RESCAN_US * 2);
    assert(!pending && mx.sleeping && !held);
    uint8_t reconnect[] = {0x10, 5, 0x41, 0x10, 2, 0x34, 0xb0};
    assert(mx_receiver_report(ADDR, 2, reconnect, sizeof(reconnect)));
    assert(!held && releases == 1);
    advance(100000);
    discover(5);
    /* No raw XY confirmation must not arm gestures, even if the CID matched. */
    memcpy(ack, pending, 20);
    ack[6] = 3;
    complete(20);
    assert(mx_receiver_report(ADDR, HIDPP, ack, sizeof(ack)));
    assert(mx.phase != READY);
    advance(RETRY_US);
    assert(pending && pending[1] == 6);
    reply(0, 0); /* Firmware feature missing. Back off before the next scan. */
    advance(RESCAN_US - 1);
    assert(!pending);
    advance(1);
    assert(pending && pending[1] == 1);
    mx_receiver_unmount(ADDR, 0);
    assert(mx.addr == ADDR);
    mx_receiver_unmount(ADDR, HIDPP);
    complete(0);
    advance(RESCAN_US);
    assert(!pending && !mx.addr && !mx.busy);
    mx_receiver_unmount(ADDR, 2);
    assert(!short_addr);
    assert(is_master_3s((uint8_t[]){0xb0, 0x43, 0, 0, 0, 0}));
    assert(is_master_3s((uint8_t[]){0xb0, 0x35, 0xb0, 0x44, 0, 0}));
    assert(!is_master_3s((uint8_t[]){0xb0, 0x23, 0, 0, 0, 0}));
    puts("MX receiver replay passed");
}

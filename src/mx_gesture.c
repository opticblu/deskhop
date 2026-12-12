/* DeskHop, GPL-3.0-only. One action per physical MX Master 3S thumb hold. */
#ifndef MX_GESTURE_TEST
#include "main.h"
#endif

typedef enum { MX_TAP, MX_LEFT, MX_RIGHT, MX_UP, MX_DOWN, MX_ACTION_COUNT } mx_action_t;
typedef struct { uint8_t modifiers, key; } mx_binding_t;
#include "mx_profile.h"

_Static_assert(MX_TAP_SLOP < MX_GESTURE_COUNTS && MX_GESTURE_COUNTS <= 32767,
               "Gesture threshold must be larger than tap jitter and fit a signed count");

static struct {
    uint8_t addr, output, os;
    bool fired, moved;
    int32_t x, y;
    uint64_t started;
} hold;

void mx_gesture_cancel(void) {
    hold.addr = 0;
}

static bool profile_active(device_t *state) {
    if (state->config_mode_active || state->gaming_mode || state->reboot_requested ||
        state->active_output >= NUM_SCREENS)
        return false;
    uint8_t os = state->config.output[state->active_output].os;
    return os == MACOS || os == WINDOWS;
}

bool mx_gesture_profile_active(void) {
    return profile_active(&global_state);
}

static bool enabled(device_t *state) {
    return !state->mouse_buttons && profile_active(state);
}

/* Send a single semantic event over UART. The destination owns BOTH key edges,
 * so a dropped packet cannot leave a modifier down. Never mutate keyboard state
 * or re-emit a held DeskHop hotkey as part of a synthetic chord. */
void mx_gesture_receive(uart_packet_t *packet, device_t *state) {
    uint8_t action = packet->data[0];
    if (action >= MX_ACTION_COUNT || !enabled(state) || !state->tud_connected ||
        state->active_output != state->board_role || packet->data[1] != state->active_output)
        return;

    uint8_t os = state->config.output[state->active_output].os;
    if (packet->data[2] != os)
        return;

    mx_binding_t binding = (os == MACOS ? mac_bindings : windows_bindings)[action];
    if (!binding.modifiers && !binding.key)
        return;

    hid_keyboard_report_t physical;
    combine_kbd_states(state, &physical);
    if (physical.modifier)
        return;
    for (int i = 0; i < KEYS_IN_USB_REPORT; i++)
        if (physical.keycode[i])
            return;

    /* Only the host core produces keyboard reports. Reserve room for the pair
       before adding either. The other core only drains this queue. */
    if (queue_get_level(&state->kbd_queue) > KBD_QUEUE_LENGTH - 2)
        return;

    hid_keyboard_report_t press = {.modifier = binding.modifiers, .keycode = {binding.key}};
    queue_try_add(&state->kbd_queue, &press);
    queue_try_add(&state->kbd_queue, &physical);
    state->last_activity[state->board_role] = time_us_64();
}

static void trigger(mx_action_t action) {
    uart_packet_t packet = {.type = MX_GESTURE_MSG,
                            .data = {action, hold.output, hold.os}};
    hold.fired = true;
    if (global_state.board_role == hold.output)
        mx_gesture_receive(&packet, &global_state);
    else
        queue_packet(packet.data, MX_GESTURE_MSG, 3);
}

static bool tracking(uint8_t addr) {
    if (!hold.addr || addr != hold.addr)
        return false;

    if (!enabled(&global_state) || global_state.active_output != hold.output ||
        global_state.config.output[hold.output].os != hold.os ||
        time_us_64() - hold.started >= MX_HOLD_MS * 1000u) {
        mx_gesture_cancel(); // Fail open if a release was missed.
        return false;
    }
    return true;
}

void mx_gesture_button(uint8_t addr, bool pressed) {
    if (pressed) {
        if (hold.addr || !addr || !enabled(&global_state))
            return;
        memset(&hold, 0, sizeof(hold));
        hold.addr = addr;
        hold.output = global_state.active_output;
        hold.os = global_state.config.output[hold.output].os;
        hold.started = time_us_64();
    } else if (tracking(addr)) {
        if (!hold.fired && !hold.moved && time_us_64() - hold.started <= MX_TAP_MS * 1000u)
            trigger(MX_TAP);
        mx_gesture_cancel();
    }
}

/* Saturate before comparing axes, even for unusually large HID deltas. */
static int32_t accumulate(int32_t current, int32_t delta) {
    const int32_t limit = 4 * MX_GESTURE_COUNTS;
    if (delta > limit - current)
        return limit;
    if (delta < -limit - current)
        return -limit;
    return current + delta;
}

void mx_gesture_motion(uint8_t addr, mouse_values_t *values) {
    if (!tracking(addr))
        return;
    if (values->buttons || values->wheel || values->pan) {
        mx_gesture_cancel();
        return;
    }

    /* HID++ supplies the gesture deltas. Never also send motion to the
       pointer if the receiver reports it on the ordinary interface. */
    values->move_x = values->move_y = 0;
}

void mx_gesture_raw(uint8_t addr, int16_t dx, int16_t dy) {
    if (!tracking(addr) || hold.fired)
        return;
    hold.x = accumulate(hold.x, dx);
    hold.y = accumulate(hold.y, dy);

    int x = abs(hold.x), y = abs(hold.y);
    hold.moved |= x > MX_TAP_SLOP || y > MX_TAP_SLOP;
    /* Require a dominant axis, so a diagonal wobble cannot pick a random Space. */
    if (x >= MX_GESTURE_COUNTS && 4 * x >= 5 * y)
        trigger(hold.x < 0 ? MX_LEFT : MX_RIGHT);
    else if (y >= MX_GESTURE_COUNTS && 4 * y >= 5 * x)
        trigger(hold.y < 0 ? MX_UP : MX_DOWN);
}

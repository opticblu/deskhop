/* DeskHop, GPL-3.0-only. Build-time settings, independent of saved DeskHop config. */
#pragma once

/* Raw mouse counts before DeskHop speed and acceleration. Increase for higher DPI. */
#define MX_GESTURE_COUNTS 80
#define MX_TAP_SLOP       24
#define MX_TAP_MS         450
#define MX_HOLD_MS        2500

/* Each entry is {modifier mask, HID key}. Use {0, 0} to disable a binding.
 * The OS comes from the existing per-output web config. The thumb wheel,
 * ratchet button, middle click and side buttons keep their normal functions. */
static const mx_binding_t mac_bindings[MX_ACTION_COUNT] = {
    [MX_TAP]   = {KEYBOARD_MODIFIER_LEFTCTRL, HID_KEY_ARROW_UP},    // Mission Control
    // Drag the desktop with the mouse. The opposite Space comes into view.
    [MX_LEFT]  = {KEYBOARD_MODIFIER_LEFTCTRL, HID_KEY_ARROW_RIGHT}, // Space on the right
    [MX_RIGHT] = {KEYBOARD_MODIFIER_LEFTCTRL, HID_KEY_ARROW_LEFT},  // Space on the left
    [MX_UP]    = {KEYBOARD_MODIFIER_LEFTCTRL, HID_KEY_ARROW_DOWN},  // App Exposé
    [MX_DOWN]  = {KEYBOARD_MODIFIER_LEFTCTRL, HID_KEY_ARROW_UP},    // Mission Control
};

static const mx_binding_t windows_bindings[MX_ACTION_COUNT] = {
    [MX_TAP]   = {KEYBOARD_MODIFIER_LEFTGUI, HID_KEY_TAB},
    [MX_LEFT]  = {KEYBOARD_MODIFIER_LEFTGUI | KEYBOARD_MODIFIER_LEFTCTRL, HID_KEY_ARROW_LEFT},
    [MX_RIGHT] = {KEYBOARD_MODIFIER_LEFTGUI | KEYBOARD_MODIFIER_LEFTCTRL, HID_KEY_ARROW_RIGHT},
    [MX_UP]    = {KEYBOARD_MODIFIER_LEFTGUI, HID_KEY_D},
    [MX_DOWN]  = {KEYBOARD_MODIFIER_LEFTGUI, 0}, // Start
};

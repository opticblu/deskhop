/* DeskHop, GPL-3.0-only. Logitech Bolt HID++ host callbacks (USB host core only). */
#pragma once

#include <stdbool.h>
#include <stdint.h>

void mx_receiver_mount(uint8_t addr, uint8_t instance, const uint8_t *desc, uint16_t len);
void mx_receiver_unmount(uint8_t addr, uint8_t instance);
bool mx_receiver_report(uint8_t addr, uint8_t instance, const uint8_t *report, uint16_t len);
void mx_receiver_task(void);
void mx_receiver_mouse_input(uint8_t addr);
bool mx_gesture_profile_active(void);

/* The ordinary HID mouse report and the HID++ button come from different interfaces. */
void mx_gesture_button(uint8_t addr, bool pressed);
void mx_gesture_raw(uint8_t addr, int16_t dx, int16_t dy);
void mx_gesture_cancel(void);

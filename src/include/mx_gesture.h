/* DeskHop, GPL-3.0-only. Called on the USB host / UART receive core. */
#pragma once

void mx_gesture_motion(uint8_t addr, mouse_values_t *values);
void mx_gesture_receive(uart_packet_t *packet, device_t *state);

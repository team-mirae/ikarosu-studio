/* Keyboard firmware glue (1209:494C): matrix on the STM32, key processing, USB HID reports. */
#ifndef IK_KEYBOARD_H
#define IK_KEYBOARD_H

#include <stdint.h>

void keyboard_init(void);  /* matrix pins; before interrupts are unmasked */
void keyboard_task(void);  /* from port_poll: matrix changes -> keys -> HID reports */

/* Debounced matrix, rows 0-6, bit c = column c closed (for AT+MATRIX). */
void matrix_snapshot(uint16_t rows[7]);
void matrix_raw(uint16_t rows[7]); /* last scan before debounce */

#endif

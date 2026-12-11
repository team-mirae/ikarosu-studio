/* Status LEDs (pins.md: PA4-PA7 select LED 1-4, PA8-PA10 colour R G B, all active low; PA14 = LED supply).
 * Only the ANSI-mode pattern exists so far (controls.md, user decision 2026-12-11). */
#ifndef IK_LEDS_H
#define IK_LEDS_H

#include <stdint.h>

#define ANSI_LED_STEP_MS 125u
#define ANSI_LED_CYCLE_MS 1000u /* LED 4, 3, 2, 1 (125 ms each), then 500 ms dark */

/* Which LED (1-4) the ANSI pattern lights at this time, or 0 for none. Portable. */
unsigned ik_ansi_led_slot(uint64_t ms);

/* Hardware: drive the pattern while `ansi` is true; everything dark and PA14 back to reset state otherwise. */
void leds_task(uint64_t ms, int ansi);

#endif

/* Status LEDs (pins.md: PA4-PA7 select LED 1-4, PA8-PA10 colour R G B, all active low; PA14 = LED supply).
 * Patterns: ANSI mode (controls.md) and the presence chord (vial.md), both user decisions 2026-12-11. */
#ifndef IK_LEDS_H
#define IK_LEDS_H

#include <stdint.h>

#define ANSI_LED_STEP_MS 125u
#define ANSI_LED_CYCLE_MS 1000u /* LED 4, 3, 2, 1 (125 ms each), then 500 ms dark */
#define OUT_BT_SHOW_MS 1500u    /* 3 x (250 ms on, 250 ms off) */
#define OUT_USB_STEP_MS 150u
#define OUT_USB_SHOW_MS 600u    /* LED 1, 2, 3, 4 */

/* What to show, highest priority first in ik_led_mode_pick. */
typedef enum {
    LED_OFF,
    LED_ANSI,     /* yellow running 4-3-2-1 */
    LED_PENDING,  /* presence request pending: all blue, 1 Hz */
    LED_CHORD,    /* A S D F held while a request is pending: all blue, steady */
    LED_GRANTED,  /* granted, 10 s window: all blue, 2 Hz */
    LED_CONFLICT, /* conflicting requests refused for 15 s: all red, 2 Hz */
    LED_BT_PAIRING,   /* bluetooth.md "Status LEDs": LED arg (slot) blue, 4 Hz */
    LED_BT_CONNECTED, /* LED arg (slot) blue, steady (2 s after a connection) */
    LED_BATTERY,      /* power.md "Battery display": arg = band 0 very low ... 3 full, 4 USB */
    LED_OUT_BT,       /* output switched to slot arg: LED arg white, 3 blinks (ms counted from the switch) */
    LED_OUT_USB,      /* output switched to USB: white 1-2-3-4, once (ms counted from the switch) */
} ik_led_mode;

enum { LED_R = 1, LED_G = 2, LED_B = 4 };

typedef struct {
    uint8_t leds; /* bit i = LED i + 1 lit */
    uint8_t rgb;  /* LED_R | LED_G | LED_B */
} ik_led_frame;

/* Which LED (1-4) the ANSI pattern lights at this time, or 0 for none. */
unsigned ik_ansi_led_slot(uint64_t ms);

/* The frame a mode shows at time ms. Portable. */
ik_led_frame ik_led_frame_at(ik_led_mode m, uint64_t ms);

/* The same with an argument (slot or band) for the Bluetooth and battery modes. */
ik_led_frame ik_led_frame_arg(ik_led_mode m, unsigned arg, uint64_t ms);

/* Presence patterns override ANSI mode; the conflict pattern overrides everything. */
ik_led_mode ik_led_mode_pick(int conflict, int granted, int chord_held, int pending, int ansi);

/* Hardware: show the frame for this mode now; everything dark and PA14 back to reset state for LED_OFF. */
void leds_task(uint64_t ms, ik_led_mode m, unsigned arg);

#endif

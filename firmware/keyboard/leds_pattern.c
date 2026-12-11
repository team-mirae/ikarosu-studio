#include "leds.h"

unsigned ik_ansi_led_slot(uint64_t ms)
{
    unsigned step = (unsigned)((ms % ANSI_LED_CYCLE_MS) / ANSI_LED_STEP_MS);
    return step < 4 ? 4u - step : 0u; /* 4, 3, 2, 1, then dark */
}

ik_led_frame ik_led_frame_at(ik_led_mode m, uint64_t ms)
{
    ik_led_frame f = {0, 0};
    unsigned s;
    switch (m) {
    case LED_ANSI:
        s = ik_ansi_led_slot(ms);
        if (s)
            f = (ik_led_frame){(uint8_t)(1u << (s - 1)), LED_R | LED_G};
        break;
    case LED_PENDING: /* 1 Hz */
        if (ms % 1000u < 500u)
            f = (ik_led_frame){0x0F, LED_B};
        break;
    case LED_CHORD:
        f = (ik_led_frame){0x0F, LED_B};
        break;
    case LED_GRANTED: /* 2 Hz */
        if (ms % 500u < 250u)
            f = (ik_led_frame){0x0F, LED_B};
        break;
    case LED_CONFLICT: /* 2 Hz */
        if (ms % 500u < 250u)
            f = (ik_led_frame){0x0F, LED_R};
        break;
    default:
        break;
    }
    return f;
}

ik_led_mode ik_led_mode_pick(int conflict, int granted, int chord_held, int pending, int ansi)
{
    if (conflict)
        return LED_CONFLICT;
    if (granted)
        return LED_GRANTED;
    if (pending)
        return chord_held ? LED_CHORD : LED_PENDING;
    return ansi ? LED_ANSI : LED_OFF;
}

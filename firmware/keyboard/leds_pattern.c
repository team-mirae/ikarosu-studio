#include "leds.h"

unsigned ik_ansi_led_slot(uint64_t ms)
{
    unsigned step = (unsigned)((ms % ANSI_LED_CYCLE_MS) / ANSI_LED_STEP_MS);
    return step < 4 ? 4u - step : 0u; /* 4, 3, 2, 1, then dark */
}

ik_led_frame ik_led_frame_at(ik_led_mode m, uint64_t ms) { return ik_led_frame_arg(m, 0, ms); }

ik_led_frame ik_led_frame_arg(ik_led_mode m, unsigned arg, uint64_t ms)
{
    static const ik_led_frame battery[5] = {{0x01, LED_R}, {0x03, LED_G}, {0x07, LED_G}, {0x0F, LED_G}, {0x0F, LED_B}};
    uint8_t slot = (arg >= 1 && arg <= 4) ? (uint8_t)(1u << (arg - 1u)) : 0;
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
    case LED_BT_PAIRING: /* 4 Hz */
        if (ms % 250u < 125u)
            f = (ik_led_frame){slot, LED_B};
        break;
    case LED_BT_CONNECTED:
        f = (ik_led_frame){slot, LED_B};
        break;
    case LED_OUT_BT:
        if (ms < OUT_BT_SHOW_MS && ms % 500u < 250u)
            f = (ik_led_frame){slot, LED_R | LED_G | LED_B};
        break;
    case LED_OUT_USB:
        if (ms < OUT_USB_SHOW_MS)
            f = (ik_led_frame){(uint8_t)(1u << (ms / OUT_USB_STEP_MS)), LED_R | LED_G | LED_B};
        break;
    case LED_BATTERY:
        if (arg <= 4)
            f = battery[arg];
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

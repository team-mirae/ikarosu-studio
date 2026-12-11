/*
 * Status-LED driver. pins.md: select lines PA4-PA7 and colour lines PA8 (R), PA9 (G), PA10 (B) are open-drain only
 * (driven low = on, released = off; output data stays 0, only the mode changes); PA14 powers the LEDs when high
 * (push-pull while a pattern runs). Wiring confirmed on JIS by the ANSI pattern (hardware log 2026-12-11).
 * With no pattern, every LED line is released and PA14 is back in its reset state.
 */
#include "../platform/platform.h"
#include "../platform/regs.h"
#include "leds.h"

#define PA PERIPH_GPIOA
static const uint8_t select_pin[4] = {4, 5, 6, 7}; /* LED 1-4, left to right */
static const uint8_t colour_pin[3] = {8, 9, 10};   /* R, G, B */
#define PIN_SUPPLY 14

static int active;
static ik_led_frame shown;

static void line(unsigned pin, int on) /* open-drain: output (low) = on, input (released) = off */
{
    uint32_t pm = irq_save(); /* the matrix interrupt also writes GPIOA's MODER (PA15) */
    GPIO_MODER(PA) = (GPIO_MODER(PA) & ~(3u << (2u * pin))) | ((on ? GPIO_MODE_OUTPUT : GPIO_MODE_INPUT) << (2u * pin));
    irq_restore(pm);
}

static void start(void)
{
    for (unsigned i = 0; i < 4; i++) {
        const ik_pin p = {PA, select_pin[i], GPIO_MODE_INPUT, 1, 0, GPIO_PULL_NONE, 0, 0};
        pin_config(&p);
    }
    for (unsigned i = 0; i < 3; i++) {
        const ik_pin p = {PA, colour_pin[i], GPIO_MODE_INPUT, 1, 0, GPIO_PULL_NONE, 0, 0};
        pin_config(&p);
    }
    const ik_pin s = {PA, PIN_SUPPLY, GPIO_MODE_OUTPUT, 0, 0, GPIO_PULL_NONE, 0, 1}; /* push-pull high */
    pin_config(&s);
    shown = (ik_led_frame){0, 0};
    active = 1;
}

static void stop(void)
{
    for (unsigned i = 0; i < 4; i++)
        line(select_pin[i], 0);
    for (unsigned i = 0; i < 3; i++)
        line(colour_pin[i], 0);
    const ik_pin s = {PA, PIN_SUPPLY, GPIO_MODE_AF, 0, 0, GPIO_PULL_DOWN, 0, 0}; /* SWCLK, pull-down */
    pin_config(&s);
    active = 0;
}

void leds_task(uint64_t ms, ik_led_mode m, unsigned arg)
{
    if (m == LED_OFF) {
        if (active)
            stop();
        return;
    }
    if (!active)
        start();
    ik_led_frame f = ik_led_frame_arg(m, arg, ms);
    if (f.leds == shown.leds && f.rgb == shown.rgb)
        return;
    /* select lines off first, colours set, then the new selection on: no wrong colour flashes in between */
    for (unsigned i = 0; i < 4; i++)
        line(select_pin[i], 0);
    for (unsigned i = 0; i < 3; i++)
        line(colour_pin[i], (f.rgb >> i) & 1u);
    for (unsigned i = 0; i < 4; i++)
        if ((f.leds >> i) & 1u)
            line(select_pin[i], 1);
    shown = f;
}

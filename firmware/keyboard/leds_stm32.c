/*
 * Status-LED driver for the ANSI pattern. pins.md: select lines PA4-PA7 and colour lines PA8-PA10 are open-drain
 * only (driven low = on, released = off; output data stays 0, only the mode changes), PA14 powers the LEDs when
 * high (push-pull while used as the gate). Yellow = red + green. All `(stock; US observed)`, unverified on JIS.
 * While the pattern is off, every LED line is released and PA14 is back in its reset state.
 */
#include "../platform/platform.h"
#include "../platform/regs.h"
#include "leds.h"

#define PA PERIPH_GPIOA
static const uint8_t select_pin[4] = {4, 5, 6, 7}; /* LED 1-4, left to right */
#define PIN_RED 8
#define PIN_GREEN 9
#define PIN_SUPPLY 14

static int active;
static unsigned lit; /* LED currently selected, 0 = none */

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
    const ik_pin r = {PA, PIN_RED, GPIO_MODE_OUTPUT, 1, 0, GPIO_PULL_NONE, 0, 0};
    const ik_pin g = {PA, PIN_GREEN, GPIO_MODE_OUTPUT, 1, 0, GPIO_PULL_NONE, 0, 0};
    pin_config(&r);
    pin_config(&g);
    const ik_pin s = {PA, PIN_SUPPLY, GPIO_MODE_OUTPUT, 0, 0, GPIO_PULL_NONE, 0, 1}; /* push-pull high */
    pin_config(&s);
    lit = 0;
    active = 1;
}

static void stop(void)
{
    for (unsigned i = 0; i < 4; i++)
        line(select_pin[i], 0);
    line(PIN_RED, 0);
    line(PIN_GREEN, 0);
    /* PA14 back to its reset state: SWCLK alternate function 0 with pull-down */
    const ik_pin s = {PA, PIN_SUPPLY, GPIO_MODE_AF, 0, 0, GPIO_PULL_DOWN, 0, 0};
    pin_config(&s);
    lit = 0;
    active = 0;
}

void leds_task(uint64_t ms, int ansi)
{
    if (!ansi) {
        if (active)
            stop();
        return;
    }
    if (!active)
        start();
    unsigned want = ik_ansi_led_slot(ms);
    if (want == lit)
        return;
    if (lit)
        line(select_pin[lit - 1], 0);
    if (want)
        line(select_pin[want - 1], 1);
    lit = want;
}

#include "leds.h"

unsigned ik_ansi_led_slot(uint64_t ms)
{
    unsigned step = (unsigned)((ms % ANSI_LED_CYCLE_MS) / ANSI_LED_STEP_MS);
    return step < 4 ? 4u - step : 0u; /* 4, 3, 2, 1, then dark */
}

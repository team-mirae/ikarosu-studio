/* I2C pin layer on PB9 (SDA) / PB8 (SCL): open-drain by construction (docs/spec/i2c.md "Electrical rules").
 * A line is "driven low" as a general-purpose output with output data 0 and open-drain type, and "released" as an
 * input with no pull: there is no state in which either pin drives high. */
#include "i2c_hal.h"

#include "../platform/platform.h"
#include "../platform/regs.h"

#define SDA_PIN 9u
#define SCL_PIN 8u

void port_poll(void); /* main.c: USB, watchdog, deadline */

static void line(unsigned pin, unsigned mode, unsigned pull)
{
    /* output level 0 and open-drain are set every time, before the mode, so output mode can only pull low */
    const ik_pin p = {PERIPH_GPIOB, pin, mode, 1, 0, pull, 0, 0};
    pin_config(&p);
}

void i2c_hal_idle_check_begin(void)
{
    line(SDA_PIN, GPIO_MODE_INPUT, GPIO_PULL_DOWN);
    line(SCL_PIN, GPIO_MODE_INPUT, GPIO_PULL_DOWN);
}

void i2c_hal_release_both(void)
{
    line(SDA_PIN, GPIO_MODE_INPUT, GPIO_PULL_NONE);
    line(SCL_PIN, GPIO_MODE_INPUT, GPIO_PULL_NONE);
}

void i2c_hal_reset_state(void)
{
    i2c_hal_release_both();
    pin_reset_state(PERIPH_GPIOB, SDA_PIN);
    pin_reset_state(PERIPH_GPIOB, SCL_PIN);
}

/* Fast path for bit toggles: only the mode bits change (input <-> output); ODR stays 0, OTYPER stays open-drain. */
static void set_mode(unsigned pin, unsigned mode)
{
    uint32_t pm = irq_save();
    GPIO_MODER(PERIPH_GPIOB) = (GPIO_MODER(PERIPH_GPIOB) & ~(3u << (2u * pin))) | (mode << (2u * pin));
    irq_restore(pm);
}

void i2c_hal_sda(int level) { set_mode(SDA_PIN, level ? GPIO_MODE_INPUT : GPIO_MODE_OUTPUT); }
void i2c_hal_scl(int level) { set_mode(SCL_PIN, level ? GPIO_MODE_INPUT : GPIO_MODE_OUTPUT); }
int i2c_hal_sda_read(void) { return (GPIO_IDR(PERIPH_GPIOB) >> SDA_PIN) & 1u; }
int i2c_hal_scl_read(void) { return (GPIO_IDR(PERIPH_GPIOB) >> SCL_PIN) & 1u; }
void i2c_hal_delay_us(uint32_t us) { platform_delay_us(us); }
uint64_t i2c_hal_now_ms(void) { return platform_now_ms(); }
void i2c_hal_poll(void) { port_poll(); }

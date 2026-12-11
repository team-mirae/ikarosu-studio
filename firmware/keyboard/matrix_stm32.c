/*
 * Matrix scan (docs/spec/matrix.md "Scanning"), run from the 1 kHz SysTick interrupt: one full pass of rows 0-6
 * per tick, so a pass completes every 1 ms whatever the main loop is doing (a console command, an I2C stretch).
 * Rows: output data 0 and open-drain are set once; a row is driven by switching it to output and released by
 * switching it back to input with pull-up, so no row or column is ever driven high.
 */
#include "../platform/platform.h"
#include "../platform/regs.h"
#include "debounce.h"
#include "keyboard.h"

static const struct {
    uint32_t port;
    uint8_t pin;
} rows[DB_ROWS] = {
    {PERIPH_GPIOB, 15}, {PERIPH_GPIOB, 14}, {PERIPH_GPIOB, 13}, {PERIPH_GPIOB, 12},
    {PERIPH_GPIOB, 11}, {PERIPH_GPIOB, 10}, {PERIPH_GPIOA, 15},
};

/* Column c is PC<col_pin[c]> (pins.md "Key matrix"). */
static const uint8_t col_pin[DB_COLS] = {15, 14, 2, 12, 11, 10, 9, 8, 7, 6, 0, 4, 3, 1, 13};

#define ROW_SETTLE_US 50u

static ik_debounce db;
static uint16_t last_raw[DB_ROWS]; /* for AT+GPIO */

void matrix_init(void)
{
    for (unsigned c = 0; c < DB_COLS; c++) {
        const ik_pin p = {PERIPH_GPIOC, col_pin[c], GPIO_MODE_INPUT, 0, 0, GPIO_PULL_UP, 0, 0};
        pin_config(&p);
    }
    for (unsigned r = 0; r < DB_ROWS; r++) {
        const ik_pin p = {rows[r].port, rows[r].pin, GPIO_MODE_INPUT, 1, 0, GPIO_PULL_UP, 0, 0};
        pin_config(&p);
    }
}

/* Interrupt context. Main-context read-modify-writes of the same MODER registers run with interrupts masked
 * (pin_config, the I2C pin layer), so this cannot race them. */
static void row_mode(unsigned r, uint32_t mode)
{
    uint32_t port = rows[r].port, shift = 2u * rows[r].pin;
    GPIO_MODER(port) = (GPIO_MODER(port) & ~(3u << shift)) | (mode << shift);
}

void platform_tick_hook(void)
{
    uint16_t raw[DB_ROWS];
    for (unsigned r = 0; r < DB_ROWS; r++) {
        row_mode(r, GPIO_MODE_OUTPUT);
        platform_delay_us(ROW_SETTLE_US);
        uint32_t idr = GPIO_IDR(PERIPH_GPIOC);
        row_mode(r, GPIO_MODE_INPUT);
        uint16_t closed = 0;
        for (unsigned c = 0; c < DB_COLS; c++)
            if (!(idr & (1u << col_pin[c])))
                closed |= (uint16_t)(1u << c);
        raw[r] = closed;
    }
    for (unsigned r = 0; r < DB_ROWS; r++)
        last_raw[r] = raw[r];
    ik_debounce_step(&db, raw);
}

void matrix_raw(uint16_t out[DB_ROWS])
{
    uint32_t pm = irq_save();
    for (unsigned r = 0; r < DB_ROWS; r++)
        out[r] = last_raw[r];
    irq_restore(pm);
}

void matrix_snapshot(uint16_t out[DB_ROWS])
{
    uint32_t pm = irq_save();
    for (unsigned r = 0; r < DB_ROWS; r++)
        out[r] = db.state[r];
    irq_restore(pm);
}

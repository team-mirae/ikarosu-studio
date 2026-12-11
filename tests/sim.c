#include "sim.h"

#include "../firmware/console/console.h"
#include "../firmware/i2c/i2c_hal.h"

#include <stdlib.h>
#include <string.h>

uint64_t sim_us;

/* ------------------------------------------------------------------------------------------ console port */

char *sim_lines[SIM_MAX_LINES];
int sim_nlines;
int sim_host_reading = 1;
int sim_last_action;

void sim_clear_output(void)
{
    for (int i = 0; i < sim_nlines; i++)
        free(sim_lines[i]);
    sim_nlines = 0;
    sim_last_action = 0;
}

void sim_type(const char *s)
{
    while (*s)
        console_rx((uint8_t)*s++);
}

int port_write_line(const char *s, size_t n, uint32_t timeout_ms)
{
    sim_us += 20; /* every write services the system once */
    if (!sim_host_reading) {
        sim_us += (uint64_t)timeout_ms * 1000u;
        return -1;
    }
    if (sim_nlines < SIM_MAX_LINES) {
        char *l = malloc(n + 1);
        memcpy(l, s, n);
        l[n] = 0;
        sim_lines[sim_nlines++] = l;
    }
    return 0;
}

void port_sleep_ms(uint32_t ms) { sim_us += (uint64_t)ms * 1000u; }
uint64_t port_now_ms(void) { return sim_us / 1000u; }

static uint8_t mem_val[1u << 16];
static uint32_t mem_addr[1u << 16];
static uint8_t mem_used[1u << 16];

void sim_mem_clear(void) { memset(mem_used, 0, sizeof mem_used); }

void sim_mem_set(uint32_t addr, const uint8_t *data, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        uint32_t a = addr + (uint32_t)i, h = (a ^ (a >> 16)) & 0xFFFFu;
        while (mem_used[h] && mem_addr[h] != a)
            h = (h + 1u) & 0xFFFFu;
        mem_used[h] = 1;
        mem_addr[h] = a;
        mem_val[h] = data[i];
    }
}

uint8_t port_read8(uint32_t a)
{
    uint32_t h = (a ^ (a >> 16)) & 0xFFFFu;
    while (mem_used[h]) {
        if (mem_addr[h] == a)
            return mem_val[h];
        h = (h + 1u) & 0xFFFFu;
    }
    return 0xEE;
}

void port_info(port_info_t *o)
{
    memset(o, 0, sizeof *o);
    o->version = "0.1.0+test";
    for (int i = 0; i < 12; i++)
        o->uid[i] = (uint8_t)(0xA0 + i); /* synthetic: never a real UID in a fixture */
    o->flash_kib = 256;
    o->vtor = 0x08008400;
    o->rcc_csr = 0x14000602;
    o->own_watchdog = 0;
    o->optr = 0xFFFFF8BB;
    o->pcrop1sr = 0xFFFFFFFF;
    o->pcrop1er = 0x00000000;
    o->wrp1ar = 0x000000FF;
    o->wrp1br = 0x000000FF;
    o->handoff_a = 0xAEDEAEDE;
    o->handoff_b = 0;
    static const uint8_t rec[16] = {0x48, 0x2e, 0x8b, 0x00, 0x9e, 0x4f, 0x01, 0x00, 0x02, 0x24};
    memcpy(o->app_record, rec, 16);
}

uint16_t sim_matrix[7];
void port_matrix(uint16_t rows[7]) { memcpy(rows, sim_matrix, sizeof sim_matrix); }
void port_gpio(port_gpio_t *g)
{
    memset(g, 0, sizeof *g);
    g->idr[1] = 0xDFFF;
    g->raw[2] = 0x0002;
}
void port_stick_info(port_stick_t *s)
{
    *s = (port_stick_t){.state = "ready", .id = 0, .attempts = 0, .packets = 12, .dropped = 1, .errors = 0,
                        .interval_ms = 10, .max_m = 44, .fail = "-", .fail_byte = -1, .last_byte = 0xFA, .taps = 3};
}
static int sim_raw_left;
void port_stick_raw(int on) { sim_raw_left = on ? 2 : 0; }
int port_stick_raw_get(int *dx, int *dy)
{
    if (!sim_raw_left)
        return 0;
    sim_raw_left--;
    *dx = -5, *dy = 5;
    return 1;
}
void port_stick_reset(void) {}

const char *const port_tune_names[PORT_TUNE_N] = {"FS", "M",    "DZ",  "FINE",  "EXP",  "KNEE",  "WIDTH",
                                                  "SM", "HOLD", "SDZ", "SFINE", "SEXP", "SKNEE", "SWIDTH"};
static const uint32_t sim_tune_default[PORT_TUNE_N] = {80, 1680, 60, 100, 1300, 700, 360, 24, 15, 60, 250, 1000, 600, 500};
static uint32_t sim_tune[PORT_TUNE_N] = {80, 1680, 60, 100, 1300, 700, 360, 24, 15, 60, 250, 1000, 600, 500};
void port_stick_tune_get(uint32_t v[PORT_TUNE_N]) { memcpy(v, sim_tune, sizeof sim_tune); }
int port_stick_tune_set(const uint32_t v[PORT_TUNE_N])
{
    if (v[0] < 10 || v[0] > 255)
        return -1;
    memcpy(sim_tune, v, sizeof sim_tune);
    return 0;
}
void port_stick_tune_default(void) { memcpy(sim_tune, sim_tune_default, sizeof sim_tune); }

void port_controls(port_controls_t *c)
{
    *c = (port_controls_t){.pads = 0x0D, .stick = 5, .profile = 2, .accel = 1, .ansi = 0, .natural_scroll = 1,
                           .natural_pointing = 1};
}

void port_enter_updater(void) { sim_last_action = 1; }
void port_restart(void) { sim_last_action = 2; }
void port_failtest(port_failtest_t w) { sim_last_action = 10 + (int)w; }

/* ------------------------------------------------------------------------------------------------ I2C bus */

sim_dev sim_devs[SIM_NDEV];
int sim_pin_mode;
int sim_master_sda = 1, sim_master_scl = 1;
int sim_external_pullups = 1;
unsigned long sim_scl_edges;
uint64_t sim_min_low_us, sim_min_high_us;
int sim_reads_in_analog;
static int bus_sda = 1, bus_scl = 1;
int sim_wp_driven_low, sim_wp_idle_high;
uint32_t sim_twr_us = 3000;
int sim_ee_corrupt_at = -1;

static int wp_high(void) { return !sim_wp_driven_low && sim_wp_idle_high; }

static void ee_commit(sim_dev *d)
{
    if (!d->page_mask)
        return;
    for (unsigned i = 0; i < 64; i++)
        if (d->page_mask >> i & 1u) {
            unsigned a = (d->page_base + i) & 0x7FFFu;
            d->mem[a] = (int)a == sim_ee_corrupt_at ? (uint8_t)~d->page[i] : d->page[i];
        }
    d->page_mask = 0;
    d->commits++;
    d->busy_until_us = sim_us + sim_twr_us;
}
static uint64_t last_scl_edge_us;

enum { S_IDLE, S_ADDR, S_ADDR_ACK, S_WRITE, S_WRITE_ACK, S_READ, S_READ_ACK, S_IGNORE };

void sim_phase_stats_reset(void)
{
    sim_scl_edges = 0;
    sim_min_low_us = sim_min_high_us = UINT64_MAX;
    last_scl_edge_us = sim_us;
}

sim_dev *sim_dev_at(uint8_t addr)
{
    for (int i = 0; i < SIM_NDEV; i++)
        if (sim_devs[i].addr == addr)
            return &sim_devs[i];
    return NULL;
}

void sim_bus_reset(void)
{
    static const uint8_t addrs[SIM_NDEV] = {0x08, 0x09, 0x0A, 0x0B, 0x54, 0x5C};
    for (int i = 0; i < SIM_NDEV; i++) {
        sim_dev *d = &sim_devs[i];
        uint8_t keep[32768];
        int is_eeprom = addrs[i] == 0x54;
        if (is_eeprom)
            memcpy(keep, d->mem, sizeof keep);
        memset(d, 0, sizeof *d);
        if (is_eeprom)
            memcpy(d->mem, keep, sizeof keep);
        d->addr = addrs[i];
        d->present = 1;
        d->kind = addrs[i] == 0x54 ? DEV_EEPROM : addrs[i] == 0x5C ? DEV_IDPAGE : DEV_PAD;
        if (d->kind == DEV_PAD) {
            for (int k = 0; k < 32; k++)
                d->mem[k] = (uint8_t)(addrs[i] << 4 | k);
            d->mem[0x06] = 0x42; /* identity byte, i2c.md vector 6 */
        }
    }
    sim_master_sda = sim_master_scl = 1;
    bus_sda = bus_scl = 1;
    sim_wp_driven_low = sim_wp_idle_high = 0;
    sim_twr_us = 3000;
    sim_ee_corrupt_at = -1;
    sim_pin_mode = 0;
    sim_external_pullups = 1;
}

static uint8_t dev_next_byte(sim_dev *d)
{
    switch (d->kind) {
    case DEV_EEPROM: {
        uint8_t v = d->mem[d->ptr & 0x7FFFu];
        d->ptr = (uint16_t)((d->ptr + 1u) & 0x7FFFu);
        return v;
    }
    case DEV_IDPAGE:
        return (uint8_t)(0x20 + (d->ptr++ & 0x1Fu));
    case DEV_PAD:
    default: {
        uint8_t v = d->ptr < 32 ? d->mem[d->ptr] : 0xFF;
        d->ptr++;
        return v;
    }
    }
}

/* Returns whether the device acknowledges a written byte. */
static int dev_write_byte(sim_dev *d, uint8_t v)
{
    unsigned want_sel = d->kind == DEV_PAD ? 1u : 2u;
    if (d->nselect < want_sel) {
        if (d->kind == DEV_PAD && v >= 0x20)
            return 0; /* i2c.md: a pad NACKs a register select of 0x20 or more */
        d->sel[d->nselect++] = v;
        if (d->nselect == want_sel) {
            if (d->kind == DEV_PAD)
                d->ptr = d->last_written = v;
            else
                d->ptr = (uint16_t)((d->sel[0] << 8 | d->sel[1]) & 0x7FFFu);
        }
        return 1;
    }
    if (d->kind == DEV_EEPROM) {
        if (wp_high())
            return 0; /* datasheet: data bytes not acknowledged, location not modified */
        unsigned i = d->ptr & 63u;
        d->page_base = (uint16_t)(d->ptr & ~63u);
        d->page[i] = v;
        d->page_mask |= 1ull << i;
        d->ptr = (uint16_t)(d->page_base | ((i + 1u) & 63u)); /* wraps inside the page */
    }
    d->data_writes++;
    return 1;
}

static void dev_scl_fall(sim_dev *d)
{
    switch (d->state) {
    case S_ADDR:
        if (d->bit == 8) {
            if ((d->shift >> 1) == d->addr && d->present && !(d->kind == DEV_EEPROM && sim_us < d->busy_until_us)) {
                d->rw = d->shift & 1;
                d->sda_low = 1;
                d->state = S_ADDR_ACK;
                if (d->hold_forever) {
                    d->hold_scl = 1;
                    d->hold_until_us = UINT64_MAX;
                } else if (d->stretch_ms) {
                    d->hold_scl = 1;
                    d->hold_until_us = sim_us + (uint64_t)d->stretch_ms * 1000u;
                }
            } else {
                d->state = S_IGNORE;
            }
        }
        break;
    case S_ADDR_ACK:
        d->sda_low = 0;
        if (d->rw) {
            if (d->kind == DEV_PAD)
                d->ptr = d->last_written; /* reads start at the last written offset */
            d->shift = dev_next_byte(d);
            d->bit = 0;
            d->sda_low = !((d->shift >> 7) & 1);
            d->state = S_READ;
        } else {
            d->nselect = 0;
            d->bit = 0;
            d->shift = 0;
            d->state = S_WRITE;
        }
        break;
    case S_WRITE:
        if (d->bit == 8) {
            if (dev_write_byte(d, d->shift)) {
                d->sda_low = 1;
                d->state = S_WRITE_ACK;
            } else {
                d->state = S_IGNORE;
            }
        }
        break;
    case S_WRITE_ACK:
        d->sda_low = 0;
        d->bit = 0;
        d->shift = 0;
        d->state = S_WRITE;
        break;
    case S_READ:
        if (d->bit == 8) {
            d->sda_low = 0;
            d->state = S_READ_ACK;
        } else {
            d->sda_low = !((d->shift >> (7 - d->bit)) & 1);
        }
        break;
    case S_READ_ACK:
        if (d->master_ack) {
            d->shift = dev_next_byte(d);
            d->bit = 0;
            d->sda_low = !((d->shift >> 7) & 1);
            d->state = S_READ;
        } else {
            d->sda_low = 0;
            d->state = S_IGNORE;
        }
        break;
    default:
        break;
    }
}

static void dev_scl_rise(sim_dev *d, int sda)
{
    switch (d->state) {
    case S_ADDR:
    case S_WRITE:
        d->shift = (uint8_t)(d->shift << 1 | (sda & 1));
        d->bit++;
        break;
    case S_READ:
        d->bit++;
        break;
    case S_READ_ACK:
        d->master_ack = !sda;
        break;
    default:
        break;
    }
}

/* Recomputes wired-AND line levels and lets devices react to edges. */
static void settle(void)
{
    for (int iter = 0; iter < 4; iter++) {
        int sda = sim_master_sda, scl = sim_master_scl;
        if (sim_pin_mode == 0 || sim_pin_mode == 1) { /* pins not driving */
            sda = scl = 1;
        }
        for (int i = 0; i < SIM_NDEV; i++) {
            sim_dev *d = &sim_devs[i];
            if (d->hold_scl && sim_us >= d->hold_until_us)
                d->hold_scl = 0;
            if (d->sda_low)
                sda = 0;
            if (d->hold_scl)
                scl = 0;
        }
        int changed = 0;
        if (scl != bus_scl) {
            uint64_t phase = sim_us - last_scl_edge_us;
            if (sim_pin_mode == 2 && sim_scl_edges > 0) {
                if (bus_scl && phase < sim_min_high_us)
                    sim_min_high_us = phase;
                if (!bus_scl && phase < sim_min_low_us)
                    sim_min_low_us = phase;
            }
            last_scl_edge_us = sim_us;
            sim_scl_edges++;
            bus_scl = scl;
            for (int i = 0; i < SIM_NDEV; i++) {
                if (scl)
                    dev_scl_rise(&sim_devs[i], sda);
                else
                    dev_scl_fall(&sim_devs[i]);
            }
            changed = 1;
        }
        if (sda != bus_sda) {
            bus_sda = sda;
            if (bus_scl) {
                for (int i = 0; i < SIM_NDEV; i++) {
                    sim_dev *d = &sim_devs[i];
                    if (!sda) { /* START or repeated START */
                        d->page_mask = 0; /* an unfinished write is abandoned */
                        d->state = S_ADDR;
                        d->bit = 0;
                        d->shift = 0;
                        d->sda_low = 0;
                    } else { /* STOP */
                        /* STOP on the clock right after an acknowledged byte (datasheet: "during the 10th clock
                         * cycle"); that clock's rising edge was counted as bit 1 of a next byte */
                        if (d->kind == DEV_EEPROM && d->state == S_WRITE && d->bit == 1)
                            ee_commit(d);
                        d->page_mask = 0;
                        d->state = S_IDLE;
                        d->sda_low = 0;
                    }
                }
            }
            changed = 1;
        }
        if (!changed)
            break;
    }
}

void i2c_hal_idle_check_begin(void)
{
    sim_pin_mode = 1;
    sim_master_sda = sim_master_scl = 1;
    settle();
}

void i2c_hal_release_both(void)
{
    sim_pin_mode = 2;
    sim_master_sda = sim_master_scl = 1;
    settle();
}

void i2c_hal_reset_state(void)
{
    sim_pin_mode = 0;
    sim_master_sda = sim_master_scl = 1;
    settle();
}

void i2c_hal_sda(int level)
{
    sim_master_sda = level ? 1 : 0;
    settle();
}

void i2c_hal_scl(int level)
{
    sim_master_scl = level ? 1 : 0;
    settle();
}

static int line_read(int which)
{
    if (sim_pin_mode == 0) {
        sim_reads_in_analog++;
        return 0;
    }
    settle();
    int v = which ? bus_scl : bus_sda;
    if (sim_pin_mode == 1 && !sim_external_pullups)
        v = 0; /* internal pull-downs win on a floating line */
    if (sim_pin_mode == 1) {
        for (int i = 0; i < SIM_NDEV; i++) {
            if (which && sim_devs[i].hold_scl)
                v = 0;
            if (!which && sim_devs[i].sda_low)
                v = 0;
        }
    }
    return v;
}

int i2c_hal_sda_read(void) { return line_read(0); }
int i2c_hal_scl_read(void) { return line_read(1); }

void i2c_hal_delay_us(uint32_t us)
{
    sim_us += us;
    settle();
}

uint64_t i2c_hal_now_ms(void) { return sim_us / 1000u; }

void (*sim_poll_hook)(void);

void i2c_hal_poll(void)
{
    sim_us += 50; /* a poll pass takes a little time */
    settle();
    if (sim_poll_hook)
        sim_poll_hook();
}

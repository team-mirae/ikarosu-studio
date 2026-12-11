/* The guarded EEPROM writer (firmware/i2c/eeprom.c), profile storage over it, and AT+EEWRITE / AT+STORE, on the
 * bit-level bus simulator with the WB24C256 write model (eeprom.md "Identified", "Writing"). */
#include <stdlib.h>

#include "../firmware/console/console.h"
#include "../firmware/i2c/eeprom.h"
#include "../firmware/i2c/i2c.h"
#include "../firmware/keyboard/storage.h"
#include "check.h"
#include "sim.h"

static uint8_t baseline[32768];
static int wp_hook_broken; /* the pin never reaches WP */
static int presence_ok = 1;

void ik_ee_wp_low(int low)
{
    if (!wp_hook_broken)
        sim_wp_driven_low = low;
}

int port_ee_write(uint16_t off, const uint8_t *data, unsigned n)
{
    if (!presence_ok)
        return IK_EE_PRESENCE;
    return (int)ik_ee_write(off, data, n);
}

void port_store(port_store_t *s)
{
    *s = (port_store_t){.writes = 1, .stopped = ik_ee_stopped(), .stop_reason = ik_ee_status_text(ik_ee_stop_reason()),
                        .last = "ok", .saves = 2, .failures = 0, .valid = {1, 0, 0, 1}, .slot = {1, 0, 0, 0},
                        .gen = {7, 0, 0, 1}, .pending = 0x4};
}

static sim_dev *ee(void) { return sim_dev_at(0x54); }

/* Stock-like content everywhere, our area blank, as on the JIS unit. */
static void fresh_eeprom(void)
{
    sim_bus_reset();
    for (unsigned i = 0; i < sizeof baseline; i++)
        baseline[i] = (uint8_t)(i * 7u + 3u);
    for (unsigned i = 0x3C00; i < 0x7F58; i++)
        baseline[i] = 0;
    memcpy(ee()->mem, baseline, sizeof baseline);
    ik_ee_reset();
    wp_hook_broken = 0;
    presence_ok = 1;
    sim_wp_idle_high = 1; /* worst case: WP held high unless the firmware drives PB7 low */
}

/* Nothing outside [lo, hi) differs from the baseline; the Identification Page never saw a data byte. */
static void check_only_changed(unsigned lo, unsigned hi)
{
    unsigned bad = 0;
    for (unsigned i = 0; i < sizeof baseline; i++)
        if ((i < lo || i >= hi) && ee()->mem[i] != baseline[i])
            bad++;
    CHECK_EQ_U(bad, 0);
    CHECK_EQ_U(sim_dev_at(0x5C)->data_writes, 0);
    for (int i = 0; i < SIM_NDEV; i++)
        if (sim_devs[i].kind == DEV_PAD)
            CHECK_EQ_U(sim_devs[i].data_writes, 0);
}

static void guards(void)
{
    fresh_eeprom();
    const uint8_t d[17] = {1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17};
    static const struct {
        uint16_t off;
        unsigned n;
    } refused[] = {
        {0x0000, 1},  {0x3BFF, 1}, {0x3BF8, 16}, {0x3BFF, 2},  {0x5A8F, 2}, {0x5A90, 1}, {0x7F58, 1},
        {0x7F80, 16}, {0x7FFF, 1}, {0x3C00, 0},  {0x3C00, 17}, {0x3C08, 9}, {0x3C0F, 2}, {0xFFFF, 1},
        {0xBC00, 1}, /* bit 15 set: the part ignores it, so it would alias 0x3C00; refused all the same */
    };
    for (unsigned i = 0; i < sizeof refused / sizeof refused[0]; i++) {
        sim_phase_stats_reset();
        CHECK_EQ_U(ik_ee_write(refused[i].off, d, refused[i].n), IK_EE_REFUSED);
        CHECK_EQ_U(sim_scl_edges, 0); /* nothing on the bus */
    }
    CHECK(!ik_ee_stopped()); /* a refusal does not stop writes */
    check_only_changed(0, 0);
    /* the edges of the area are writable */
    CHECK_EQ_U(ik_ee_write(0x3C00, d, 16), IK_EE_OK);
    CHECK_EQ_U(ik_ee_write(0x5A80, d, 16), IK_EE_OK);
    CHECK_EQ_U(ik_ee_write(0x5A8F, d, 1), IK_EE_OK);
    CHECK_MEM(ee()->mem + 0x3C00, d, 16);
    CHECK_MEM(ee()->mem + 0x5A80, d, 15);
    CHECK_EQ_U(ee()->mem[0x5A8F], 1); /* the last write */
    check_only_changed(0x3C00, 0x5A90);
}

static void one_chunk(void)
{
    fresh_eeprom();
    const uint8_t d[16] = {0xA5, 0x5A, 0, 0xFF, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    uint64_t t0 = sim_us;
    CHECK_EQ_U(ik_ee_write(0x5A80, d, 16), IK_EE_OK);
    CHECK_MEM(ee()->mem + 0x5A80, d, 16);
    CHECK_EQ_U(ee()->commits, 1);
    CHECK(sim_us - t0 >= 3000);    /* waited out the write cycle (ACK polling) */
    CHECK(sim_us - t0 < 20000);
    CHECK_EQ_U(sim_wp_driven_low, 0); /* released afterwards */
    CHECK(!ik_i2c_in_use());
    /* zeroes back: the baseline again */
    const uint8_t z[16] = {0};
    CHECK_EQ_U(ik_ee_write(0x5A80, z, 16), IK_EE_OK);
    check_only_changed(0, 0);
    /* partial chunk inside a 16-byte block */
    CHECK_EQ_U(ik_ee_write(0x4003, d, 5), IK_EE_OK);
    CHECK_MEM(ee()->mem + 0x4003, d, 5);
    check_only_changed(0x4003, 0x4008);
}

static void failures(void)
{
    const uint8_t d[4] = {9, 8, 7, 6};
    /* WP never driven low (pin not wired as assumed): data NACKed, nothing written, writes stop */
    fresh_eeprom();
    wp_hook_broken = 1;
    CHECK_EQ_U(ik_ee_write(0x4000, d, 4), IK_EE_PROTECTED);
    CHECK(ik_ee_stopped());
    CHECK_EQ_U(ik_ee_stop_reason(), IK_EE_PROTECTED);
    check_only_changed(0, 0);
    wp_hook_broken = 0;
    sim_phase_stats_reset();
    CHECK_EQ_U(ik_ee_write(0x4000, d, 4), IK_EE_STOPPED);
    CHECK_EQ_U(sim_scl_edges, 0);
    /* WP floating with the part's pull-down: writes work without driving it (datasheet) */
    fresh_eeprom();
    wp_hook_broken = 1;
    sim_wp_idle_high = 0;
    CHECK_EQ_U(ik_ee_write(0x4000, d, 4), IK_EE_OK);
    /* a bad cell: verify fails, writes stop */
    fresh_eeprom();
    sim_ee_corrupt_at = 0x4002;
    CHECK_EQ_U(ik_ee_write(0x4000, d, 4), IK_EE_VERIFY);
    CHECK(ik_ee_stopped());
    CHECK_EQ_U(sim_wp_driven_low, 0);
    /* a write cycle that never ends */
    fresh_eeprom();
    sim_twr_us = 50000;
    CHECK_EQ_U(ik_ee_write(0x4000, d, 4), IK_EE_CYCLE);
    CHECK(ik_ee_stopped());
    CHECK_EQ_U(sim_wp_driven_low, 0);
    /* device missing: bus error */
    fresh_eeprom();
    ee()->present = 0;
    CHECK_EQ_U(ik_ee_write(0x4000, d, 4), IK_EE_BUS);
    CHECK(ik_ee_stopped());
    ee()->present = 1;
}

/* A write attempted from system code run inside a transfer's wait (clock stretch) is refused as busy, and the
 * outer transfer completes. */
static ik_ee_status nested_status;
static int nested_calls;
static void nested_hook(void)
{
    if (!ik_i2c_in_use())
        return;
    nested_calls++;
    const uint8_t d[1] = {0x77};
    nested_status = ik_ee_write(0x4000, d, 1);
}

static void nesting(void)
{
    fresh_eeprom();
    ee()->stretch_ms = 5;
    sim_poll_hook = nested_hook;
    uint8_t buf[4];
    CHECK_EQ_U(ik_ee_read(0x0000, buf, 4), 0);
    sim_poll_hook = NULL;
    ee()->stretch_ms = 0;
    CHECK(nested_calls > 0);
    CHECK_EQ_U(nested_status, IK_EE_BUSY);
    CHECK_MEM(buf, baseline, 4);
    CHECK(!ik_ee_stopped());
    check_only_changed(0, 0);
}

static void fill(ik_keymap *km, unsigned seed)
{
    uint16_t *p = &(*km)[0][0][0];
    for (unsigned i = 0; i < KM_LAYERS * KM_ROWS * KM_COLS; i++)
        p[i] = (uint16_t)(i * 2654435761u >> 7 ^ seed);
}

static void storage(void)
{
    static ik_keymap prof[4], loaded[4], v1, v2, v3;
    ik_store st;
    fresh_eeprom();
    fill(&v1, 1), fill(&v2, 2), fill(&v3, 3);
    for (unsigned p = 0; p < 4; p++)
        fill(&prof[p], 100 + p);
    memcpy(loaded, prof, sizeof prof);
    ik_store_load(&st, loaded); /* blank area: built-ins stay */
    CHECK(!st.load_error);
    CHECK(!st.valid[0] && !st.valid[3]);
    CHECK_MEM(loaded, prof, sizeof prof);

    uint64_t t0 = sim_us;
    CHECK_EQ_U(ik_store_save(&st, 0, &v1), 0);
    printf("one profile save: %llu ms simulated\n", (unsigned long long)((sim_us - t0) / 1000u));
    CHECK(st.valid[0] && st.slot[0] == 0 && st.gen[0] == 1);
    check_only_changed(0x3C10, 0x3C10 + 976);
    CHECK_EQ_U(ik_store_save(&st, 0, &v2), 0);
    CHECK(st.slot[0] == 1 && st.gen[0] == 2);
    CHECK_EQ_U(ik_store_save(&st, 3, &v3), 0);
    check_only_changed(0x3C10, 0x5A90);

    ik_store st2;
    memcpy(loaded, prof, sizeof prof);
    ik_store_load(&st2, loaded);
    CHECK_MEM(loaded[0], v2, sizeof v2);
    CHECK_MEM(loaded[1], prof[1], sizeof v2);
    CHECK_MEM(loaded[3], v3, sizeof v3);
    CHECK(st2.valid[0] && st2.slot[0] == 1 && st2.gen[0] == 2);

    /* a save that fails half-way (bad cell in slot A's data): slot B, the previous copy, stays in charge */
    sim_ee_corrupt_at = 0x3C10 + 16 + 500;
    CHECK_EQ_U(ik_store_save(&st2, 0, &v3), -1);
    CHECK(ik_ee_stopped());
    sim_ee_corrupt_at = -1;
    ik_ee_reset();
    memcpy(loaded, prof, sizeof prof);
    ik_store_load(&st2, loaded);
    CHECK_MEM(loaded[0], v2, sizeof v2);
    CHECK(st2.slot[0] == 1 && st2.gen[0] == 2);
    /* and the next save goes to slot A again and wins */
    CHECK_EQ_U(ik_store_save(&st2, 0, &v3), 0);
    CHECK(st2.slot[0] == 0 && st2.gen[0] == 3);
    memcpy(loaded, prof, sizeof prof);
    ik_store_load(&st2, loaded);
    CHECK_MEM(loaded[0], v3, sizeof v3);
    check_only_changed(0x3C10, 0x5A90);

    /* writes refused while stopped: a save fails without touching the bus */
    fresh_eeprom();
    sim_twr_us = 50000;
    ik_store st3;
    ik_store_load(&st3, loaded);
    CHECK_EQ_U(ik_store_save(&st3, 1, &v1), -1);
    sim_twr_us = 3000;
    sim_phase_stats_reset();
    CHECK_EQ_U(ik_store_save(&st3, 1, &v1), -1);
    CHECK_EQ_U(sim_scl_edges, 0);
}

static void expect1(const char *in, const char *l0, const char *l1)
{
    sim_clear_output();
    sim_type(in);
    CHECK_EQ_U(sim_nlines, l1 ? 2 : 1);
    if (sim_nlines >= 1)
        CHECK_STR(sim_lines[0], l0);
    if (l1 && sim_nlines >= 2)
        CHECK_STR(sim_lines[1], l1);
}

static void console(void)
{
    fresh_eeprom();
    console_init();
    expect1("AT+EEWRITE=5a80,00112233\r", "ERROR: no I2C lease", NULL);
    expect1("AT+I2CLEASE=20000\r", "+LEASE: granted_ms=20000", "OK");
    expect1("AT+EEWRITE=5a80,00112233\r", "+EEWRITE: off=0x5a80 n=4", "OK");
    CHECK_EQ_U(ee()->mem[0x5A83], 0x33);
    expect1("AT+EEREAD=PB9,PB8,54,5a80,4\r", "+EE: addr=0x54 off=0x5a80 data=00112233", "OK");
    expect1("AT+EEWRITE=0x5A80,000102030405060708090A0B0C0D0E0F\r", "+EEWRITE: off=0x5a80 n=16", "OK");
    expect1("AT+EEWRITE=5a80,000102030405060708090a0b0c0d0e0f10\r",
            "ERROR: usage: AT+EEWRITE=<off>,<hex bytes>", NULL); /* 17 bytes */
    expect1("AT+EEWRITE=5a80,001\r", "ERROR: usage: AT+EEWRITE=<off>,<hex bytes>", NULL);
    expect1("AT+EEWRITE=5a80,zz\r", "ERROR: usage: AT+EEWRITE=<off>,<hex bytes>", NULL);
    expect1("AT+EEWRITE=5a80,\r", "ERROR: usage: AT+EEWRITE=<off>,<hex bytes>", NULL);
    expect1("AT+EEWRITE=10000,00\r", "ERROR: usage: AT+EEWRITE=<off>,<hex bytes>", NULL);
    expect1("AT+EEWRITE=7f80,00\r", "ERROR: outside the writable area", NULL);
    expect1("AT+EEWRITE=3bff,0000\r", "ERROR: outside the writable area", NULL);
    expect1("AT+EEWRITE=5a8e,000000\r", "ERROR: outside the writable area", NULL);
    presence_ok = 0;
    expect1("AT+EEWRITE=5a80,00\r", "ERROR: presence required", NULL);
    presence_ok = 1;
    expect1("AT+STORE\r",
            "+STORE: writes=1 stopped=0 saves=2 failed=0 last=ok load_error=0 stored=B7,-,-,A1 pending=0010", "OK");
    sim_twr_us = 50000;
    expect1("AT+EEWRITE=5a80,00\r", "ERROR: write cycle timeout", NULL);
    expect1("AT+EEWRITE=5a80,00\r", "ERROR: writes stopped", NULL);
    expect1("AT+STORE\r",
            "+STORE: writes=1 stopped=1 (write cycle timeout) saves=2 failed=0 last=ok load_error=0 "
            "stored=B7,-,-,A1 pending=0010",
            "OK");
    expect1("AT+I2CLEASE=0\r", "+LEASE: granted_ms=0", "OK");
    check_only_changed(0x5A80, 0x5A90);
}

int main(void)
{
    guards();
    one_chunk();
    failures();
    nesting();
    storage();
    console();
    TEST_DONE("test_eeprom");
}

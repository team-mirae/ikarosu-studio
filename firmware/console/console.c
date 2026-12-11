/*
 * Diagnostic console: line discipline, command parser and the milestone-1 commands (docs/spec/console.md,
 * i2c.md, eeprom.md). Portable C: every hardware access goes through port.h or the I2C master.
 */
#include "console.h"

#include "../../common/crc32.h"
#include "../i2c/i2c.h"
#include "fmt.h"
#include "port.h"

#ifndef IK_CONSOLE_BUS
#define IK_CONSOLE_BUS 1 /* pad-bus commands; off in the keyboard firmware until its spec allows them */
#endif
#ifndef IK_CONSOLE_EEREAD
#define IK_CONSOLE_EEREAD IK_CONSOLE_BUS /* the read-only EEPROM pair (I2CLEASE, EEREAD) on its own */
#endif
#ifndef IK_CONSOLE_MATRIX
#define IK_CONSOLE_MATRIX 0 /* AT+MATRIX, in images that scan the matrix */
#endif
#ifndef IK_CONSOLE_EEWRITE
#define IK_CONSOLE_EEWRITE 0 /* AT+EEWRITE and AT+STORE: keyboard firmware with profile storage */
#endif
#if IK_CONSOLE_EEWRITE
#include "../i2c/eeprom.h"
#if !IK_CONSOLE_EEREAD
#error "AT+EEWRITE needs the I2C lease (IK_CONSOLE_EEREAD)"
#endif
#endif

#define OUT_TIMEOUT_MS 250u
#define DUMP_TIMEOUT_MS 2000u
#define MAX_ARGS 8u
#define DUMP_LINE_BYTES 32u
#define EXIT_PAUSE_MS 100u /* "OK", then about 100 ms so the host reads it */

/* T_op per command (i2c.md, decimal ms). */
#define TOP_SCAN 5050u
#define TOP_READ(n) (1205u + 2u * (n))
#define TOP_WRRD(n) (1209u + 2u * (n))
#define TOP_EEREAD(n) (1211u + 2u * (n))
#define TOP_EEWRITE 2600u /* write, ACK polling (10 ms), read back */

/* ------------------------------------------------------------------------------------------------ output */

static void put(const ik_line *l, uint32_t timeout_ms) { (void)port_write_line(l->buf, l->n, timeout_ms); }

static void put_str(const char *s)
{
    ik_line l;
    lb_reset(&l);
    lb_str(&l, s);
    put(&l, OUT_TIMEOUT_MS);
}

static void ok(void) { put_str("OK"); }

static void error(const char *reason)
{
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "ERROR: ");
    lb_str(&l, reason);
    put(&l, OUT_TIMEOUT_MS);
}

/* ------------------------------------------------------------------------------------------------ parsing */

static char upper(char c) { return (c >= 'a' && c <= 'z') ? (char)(c - 'a' + 'A') : c; }

static int eq_nocase(const char *a, const char *b)
{
    while (*a && *b)
        if (upper(*a++) != upper(*b++))
            return 0;
    return *a == *b;
}

static int hexval(char c)
{
    if (c >= '0' && c <= '9')
        return c - '0';
    c = upper(c);
    if (c >= 'A' && c <= 'F')
        return c - 'A' + 10;
    return -1;
}

/* Hex with optional 0x/0X; value must fit 32 bits. */
static int parse_hex(const char *s, uint32_t *out)
{
    if (s[0] == '0' && (s[1] == 'x' || s[1] == 'X'))
        s += 2;
    if (!*s)
        return -1;
    uint64_t v = 0;
    for (; *s; s++) {
        int d = hexval(*s);
        if (d < 0)
            return -1;
        v = v << 4 | (uint64_t)d;
        if (v > 0xFFFFFFFFu)
            return -1;
    }
    *out = (uint32_t)v;
    return 0;
}

__attribute__((unused)) static int parse_dec(const char *s, uint32_t *out)
{
    if (!*s)
        return -1;
    uint64_t v = 0;
    for (; *s; s++) {
        if (*s < '0' || *s > '9')
            return -1;
        v = v * 10u + (uint64_t)(*s - '0');
        if (v > 0xFFFFFFFFu)
            return -1;
    }
    *out = (uint32_t)v;
    return 0;
}

/* --------------------------------------------------------------------------------------------- commands */

typedef struct cmd cmd_t;
struct cmd {
    const char *verb;
    const char *syntax; /* also the usage error text */
    const char *help;
    void (*run)(const cmd_t *c, unsigned argc, char **argv);
    unsigned min_args, max_args;
};

static void usage(const cmd_t *c)
{
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "ERROR: usage: ");
    lb_str(&l, c->syntax);
    put(&l, OUT_TIMEOUT_MS);
}

static void cmd_help(const cmd_t *c, unsigned argc, char **argv);

static void cmd_info(const cmd_t *c, unsigned argc, char **argv)
{
    (void)c, (void)argc, (void)argv;
    port_info_t in;
    port_info(&in);
    ik_line l;
#define KV_BEGIN(key) (lb_reset(&l), lb_str(&l, "+INFO: " key "="))
#define KV_END() put(&l, OUT_TIMEOUT_MS)
    KV_BEGIN("version"), lb_str(&l, in.version), KV_END();
    KV_BEGIN("uid"), lb_bytes(&l, in.uid, 12), KV_END();
    KV_BEGIN("flash_kib"), lb_dec(&l, in.flash_kib), KV_END();
    KV_BEGIN("vtor"), lb_hex(&l, in.vtor, 8), KV_END();
    KV_BEGIN("rcc_csr"), lb_hex(&l, in.rcc_csr, 8), KV_END();
    KV_BEGIN("own_watchdog"), lb_str(&l, in.own_watchdog ? "true" : "false"), KV_END();
    KV_BEGIN("optr"), lb_hex(&l, in.optr, 8), KV_END();
    uint8_t rdp = (uint8_t)in.optr;
    KV_BEGIN("rdp"), lb_str(&l, rdp == 0xAA ? "0" : rdp == 0xCC ? "2" : "1"), KV_END();
    KV_BEGIN("pcrop1sr"), lb_hex(&l, in.pcrop1sr, 8), KV_END();
    KV_BEGIN("pcrop1er"), lb_hex(&l, in.pcrop1er, 8), KV_END();
    KV_BEGIN("wrp1ar"), lb_hex(&l, in.wrp1ar, 8), KV_END();
    KV_BEGIN("wrp1br"), lb_hex(&l, in.wrp1br, 8), KV_END();
    KV_BEGIN("handoff_a"), lb_hex(&l, in.handoff_a, 8), KV_END();
    KV_BEGIN("handoff_b"), lb_hex(&l, in.handoff_b, 8), KV_END();
    KV_BEGIN("app_record"), lb_bytes(&l, in.app_record, 16), KV_END();
#undef KV_BEGIN
#undef KV_END
    ok();
}

/* console.md "AT+DUMP": readable ranges, inclusive. */
static const struct {
    uint32_t first, last;
} dump_ranges[] = {
    {0x08000000u, 0x0803FFFFu}, /* flash */
    {0x1FFF0000u, 0x1FFF780Fu}, /* system memory, OTP, device ID, option bytes */
    {0x20000000u, 0x2000FFFFu}, /* RAM */
};

static int dump_allowed(uint32_t addr, uint32_t len)
{
    if (len == 0)
        return 0;
    uint64_t last = (uint64_t)addr + len - 1u;
    for (unsigned i = 0; i < sizeof dump_ranges / sizeof dump_ranges[0]; i++)
        if (addr >= dump_ranges[i].first && last <= dump_ranges[i].last)
            return 1;
    return 0;
}

static void cmd_dump(const cmd_t *c, unsigned argc, char **argv)
{
    (void)argc;
    uint32_t addr, len;
    if (parse_hex(argv[0], &addr) || parse_hex(argv[1], &len)) {
        usage(c);
        return;
    }
    if (!dump_allowed(addr, len)) {
        error("outside flash, system memory and RAM");
        return;
    }
    uint32_t crc = IK_CRC32_INIT;
    uint8_t chunk[DUMP_LINE_BYTES];
    ik_line l;
    for (uint32_t done = 0; done < len;) {
        uint32_t n = len - done < DUMP_LINE_BYTES ? len - done : DUMP_LINE_BYTES;
        for (uint32_t i = 0; i < n; i++)
            chunk[i] = port_read8(addr + done + i);
        crc = ik_crc32_update(crc, chunk, n);
        lb_reset(&l);
        lb_str(&l, "+DUMP: ");
        lb_hex(&l, addr + done, 8);
        lb_char(&l, ' ');
        lb_bytes(&l, chunk, n);
        if (port_write_line(l.buf, l.n, DUMP_TIMEOUT_MS) != 0) {
            error("host stopped reading; dump incomplete");
            return;
        }
        done += n;
    }
    lb_reset(&l);
    lb_str(&l, "+CRC: crc32=");
    lb_hex(&l, crc ^ 0xFFFFFFFFu, 8);
    lb_str(&l, " len=");
    lb_hexmin(&l, len);
    put(&l, OUT_TIMEOUT_MS);
    ok();
}

#if IK_CONSOLE_BUS || IK_CONSOLE_EEREAD
/* ----------------------------------------------------------------------------------------------- I2C bus */

static uint64_t lease_until; /* port_now_ms() value at which the lease ends; 0 = none */

uint64_t console_lease_remaining_ms(void)
{
    uint64_t now = port_now_ms();
    return lease_until > now ? lease_until - now : 0;
}

static void cmd_lease(const cmd_t *c, unsigned argc, char **argv)
{
    (void)argc;
    uint32_t ms;
    if (parse_dec(argv[0], &ms)) {
        usage(c);
        return;
    }
    lease_until = ms ? port_now_ms() + ms : 0;
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "+LEASE: granted_ms=");
    lb_dec(&l, (uint32_t)console_lease_remaining_ms());
    put(&l, OUT_TIMEOUT_MS);
    ok();
}

/* Shared front half of every bus command. Returns 0 if the command may drive the bus. */
static int bus_args(const cmd_t *c, char **argv)
{
    if (!eq_nocase(argv[0], "PB9") || !eq_nocase(argv[1], "PB8")) {
        (void)c;
        error("only PB9,PB8");
        return -1;
    }
    return 0;
}

static int bus_lease(uint32_t t_op)
{
    uint64_t have = console_lease_remaining_ms();
    if (have == 0) {
        error("no I2C lease");
        return -1;
    }
    if (have < t_op) {
        ik_line l;
        lb_reset(&l);
        lb_str(&l, "+LEASE: need_ms=");
        lb_dec(&l, t_op);
        lb_str(&l, " have_ms=");
        lb_dec(&l, (uint32_t)have);
        put(&l, OUT_TIMEOUT_MS);
        error("lease too short");
        return -1;
    }
    return 0;
}

static int bus_status(ik_i2c_status st)
{
    switch (st) {
    case IK_I2C_OK:
        return 0;
    case IK_I2C_NACK:
        error("no ack");
        break;
    case IK_I2C_TIMEOUT:
        error("bus timeout");
        break;
    case IK_I2C_NOT_IDLE:
        error("both lines must idle high");
        break;
    case IK_I2C_BUSY:
        error("bus busy");
        break;
    case IK_I2C_DATA_NACK:
        error("no ack");
        break;
    }
    return -1;
}

/* addr < 0x80, n 1..0x20 */
static int parse_addr(const char *s, uint8_t *out)
{
    uint32_t v;
    if (parse_hex(s, &v) || v >= 0x80u)
        return -1;
    *out = (uint8_t)v;
    return 0;
}

static int parse_count(const char *s, unsigned *out)
{
    uint32_t v;
    if (parse_hex(s, &v) || v < 1u || v > 32u)
        return -1;
    *out = v;
    return 0;
}

__attribute__((unused)) static void cmd_scan(const cmd_t *c, unsigned argc, char **argv)
{
    (void)argc;
    if (bus_args(c, argv) || bus_lease(TOP_SCAN))
        return;
    uint8_t found[IK_I2C_SCAN_LAST - IK_I2C_SCAN_FIRST + 1u];
    unsigned n = 0;
    if (bus_status(ik_i2c_scan(TOP_SCAN, found, &n)))
        return;
    ik_line l;
    for (unsigned i = 0; i < n; i++) {
        lb_reset(&l);
        lb_str(&l, "+I2C: addr=0x");
        lb_hex(&l, found[i], 2);
        put(&l, OUT_TIMEOUT_MS);
    }
    lb_reset(&l);
    lb_str(&l, "+SCAN: count=");
    lb_dec(&l, n);
    put(&l, OUT_TIMEOUT_MS);
    ok();
}

__attribute__((unused)) static void cmd_read(const cmd_t *c, unsigned argc, char **argv)
{
    (void)argc;
    uint8_t addr, data[32];
    unsigned n;
    if (bus_args(c, argv))
        return;
    if (parse_addr(argv[2], &addr) || parse_count(argv[3], &n)) {
        usage(c);
        return;
    }
    if (bus_lease(TOP_READ(n)) || bus_status(ik_i2c_read(addr, data, n, TOP_READ(n))))
        return;
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "+DATA: addr=0x");
    lb_hex(&l, addr, 2);
    lb_str(&l, " data=");
    lb_bytes(&l, data, n);
    put(&l, OUT_TIMEOUT_MS);
    ok();
}

__attribute__((unused)) static void cmd_wrrd(const cmd_t *c, unsigned argc, char **argv)
{
    (void)argc;
    uint8_t addr, data[32];
    uint32_t reg;
    unsigned n;
    if (bus_args(c, argv))
        return;
    if (parse_addr(argv[2], &addr) || parse_hex(argv[3], &reg) || reg > 0xFFu || parse_count(argv[4], &n)) {
        usage(c);
        return;
    }
    uint8_t sel = (uint8_t)reg;
    if (bus_lease(TOP_WRRD(n)) || bus_status(ik_i2c_select_read(addr, &sel, 1, data, n, TOP_WRRD(n))))
        return;
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "+DATA: addr=0x");
    lb_hex(&l, addr, 2);
    lb_str(&l, " reg=0x");
    lb_hex(&l, sel, 2);
    lb_str(&l, " data=");
    lb_bytes(&l, data, n);
    put(&l, OUT_TIMEOUT_MS);
    ok();
}

static void cmd_eeread(const cmd_t *c, unsigned argc, char **argv)
{
    (void)argc;
    uint8_t addr, data[32];
    uint32_t off;
    unsigned n;
    if (bus_args(c, argv))
        return;
    if (parse_addr(argv[2], &addr) || parse_hex(argv[3], &off) || off > 0xFFFFu || parse_count(argv[4], &n)) {
        usage(c);
        return;
    }
    const uint8_t sel[2] = {(uint8_t)(off >> 8), (uint8_t)off}; /* sent as given; the part ignores bit 15 */
    if (bus_lease(TOP_EEREAD(n)) || bus_status(ik_i2c_select_read(addr, sel, 2, data, n, TOP_EEREAD(n))))
        return;
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "+EE: addr=0x");
    lb_hex(&l, addr, 2);
    lb_str(&l, " off=0x");
    lb_hex(&l, off, 4);
    lb_str(&l, " data=");
    lb_bytes(&l, data, n);
    put(&l, OUT_TIMEOUT_MS);
    ok();
}

#endif /* IK_CONSOLE_BUS || IK_CONSOLE_EEREAD */

#if IK_CONSOLE_MATRIX
/* AT+MATRIX: the debounced matrix once, one hex word per scanned row, bit c = column c closed (matrix.md test
 * vector 3; DIP switches included). Read-only. */
static void cmd_matrix(const cmd_t *c, unsigned argc, char **argv)
{
    (void)c, (void)argc, (void)argv;
    uint16_t rows[7];
    port_matrix(rows);
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "+MATRIX:");
    for (unsigned r = 0; r < 7; r++) {
        lb_str(&l, " r");
        lb_dec(&l, r);
        lb_char(&l, '=');
        lb_hex(&l, rows[r], 4);
    }
    put(&l, OUT_TIMEOUT_MS);
    ok();
}

/* AT+GPIO: read-only. Input, mode, pull, type and output registers of ports A, B and C, read between matrix scans
 * (no row is driven then), and the last raw scan before debounce. Changes nothing. */
static void cmd_gpio(const cmd_t *c, unsigned argc, char **argv)
{
    (void)c, (void)argc, (void)argv;
    port_gpio_t g;
    port_gpio(&g);
    ik_line l;
    for (unsigned p = 0; p < 3; p++) {
        lb_reset(&l);
        lb_str(&l, "+GPIO: port=");
        lb_char(&l, (char)('A' + p));
        lb_str(&l, " idr=");
        lb_hex(&l, g.idr[p], 4);
        lb_str(&l, " moder=");
        lb_hex(&l, g.moder[p], 8);
        lb_str(&l, " pupdr=");
        lb_hex(&l, g.pupdr[p], 8);
        lb_str(&l, " otyper=");
        lb_hex(&l, g.otyper[p], 4);
        lb_str(&l, " odr=");
        lb_hex(&l, g.odr[p], 4);
        put(&l, OUT_TIMEOUT_MS);
    }
    lb_reset(&l);
    lb_str(&l, "+GPIO: raw");
    for (unsigned r = 0; r < 7; r++) {
        lb_str(&l, " r");
        lb_dec(&l, r);
        lb_char(&l, '=');
        lb_hex(&l, g.raw[r], 4);
    }
    put(&l, OUT_TIMEOUT_MS);
    ok();
}

/* AT+STICKINFO (stick.md "Console"): driver state and statistics. Read-only; clears max_m. */
static void cmd_stickinfo(const cmd_t *c, unsigned argc, char **argv)
{
    (void)c, (void)argc, (void)argv;
    port_stick_t s;
    port_stick_info(&s);
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "+STICKINFO: state=");
    lb_str(&l, s.state);
    lb_str(&l, " id=");
    if (s.id < 0)
        lb_char(&l, '-');
    else
        lb_hex(&l, (uint32_t)s.id, 2);
    lb_str(&l, " attempts=");
    lb_dec(&l, s.attempts);
    lb_str(&l, " packets=");
    lb_dec(&l, s.packets);
    lb_str(&l, " dropped=");
    lb_dec(&l, s.dropped);
    lb_str(&l, " errors=");
    lb_dec(&l, s.errors);
    lb_str(&l, " interval_ms=");
    lb_dec(&l, s.interval_ms);
    lb_str(&l, " max_m=");
    lb_dec(&l, s.max_m);
    lb_str(&l, " taps=");
    lb_dec(&l, s.taps);
    put(&l, OUT_TIMEOUT_MS);
    lb_reset(&l);
    lb_str(&l, "+STICKINFO: edges=");
    lb_dec(&l, s.edges);
    lb_str(&l, " bytes=");
    lb_dec(&l, s.bytes);
    lb_str(&l, " fail=");
    lb_str(&l, s.fail);
    lb_str(&l, " fail_byte=");
    if (s.fail_byte < 0)
        lb_char(&l, '-');
    else
        lb_hex(&l, (uint32_t)s.fail_byte, 2);
    lb_str(&l, " last_byte=");
    if (s.last_byte < 0)
        lb_char(&l, '-');
    else
        lb_hex(&l, (uint32_t)s.last_byte, 2);
    lb_str(&l, " send_stage=");
    lb_dec(&l, s.send_fail);
    lb_str(&l, " seen=");
    if (!s.seen_n)
        lb_char(&l, '-');
    for (unsigned i = 0; i < s.seen_n; i++)
        lb_hex(&l, s.seen[i], 2);
    put(&l, OUT_TIMEOUT_MS);
    ok();
}

static void lb_sdec(ik_line *l, int v)
{
    if (v < 0) {
        lb_char(l, '-');
        lb_dec(l, (uint32_t)-v);
    } else {
        lb_dec(l, (uint32_t)v);
    }
}

/* AT+STICKRAW=<ms>: each accepted packet as +STICKRAW: <dx>,<dy> (the stick's own frame), for ms. Read-only. */
static void cmd_stickraw(const cmd_t *c, unsigned argc, char **argv)
{
    (void)argc;
    uint32_t ms;
    if (parse_dec(argv[0], &ms) || ms < 1 || ms > 10000) {
        usage(c);
        return;
    }
    port_stick_raw(1);
    uint64_t until = port_now_ms() + ms;
    while (port_now_ms() < until) {
        port_sleep_ms(1);
        int dx, dy;
        while (port_stick_raw_get(&dx, &dy)) {
            ik_line l;
            lb_reset(&l);
            lb_str(&l, "+STICKRAW: ");
            lb_sdec(&l, dx);
            lb_char(&l, ',');
            lb_sdec(&l, dy);
            put(&l, OUT_TIMEOUT_MS);
        }
    }
    port_stick_raw(0);
    ok();
}

/* AT+STICKRESET: re-initialize the stick (power cycle). Replies at once. */
static void cmd_stickreset(const cmd_t *c, unsigned argc, char **argv)
{
    (void)c, (void)argc, (void)argv;
    port_stick_reset();
    ok();
}

/* AT+STICKTUNE[=<name>,<value> | =DEFAULT]: show or change one pointer-curve parameter (RAM only). */
static void cmd_sticktune(const cmd_t *c, unsigned argc, char **argv)
{
    uint32_t v[PORT_TUNE_N];
    if (argc == 1) {
        if (!eq_nocase(argv[0], "DEFAULT")) {
            usage(c);
            return;
        }
        port_stick_tune_default();
    } else if (argc == 2) {
        port_stick_tune_get(v);
        unsigned i = 0;
        while (i < PORT_TUNE_N && !eq_nocase(argv[0], port_tune_names[i]))
            i++;
        uint32_t x;
        if (i == PORT_TUNE_N || parse_dec(argv[1], &x)) {
            usage(c);
            return;
        }
        v[i] = x;
        if (port_stick_tune_set(v)) {
            error("out of range");
            return;
        }
    }
    port_stick_tune_get(v);
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "+STICKTUNE:");
    for (unsigned i = 0; i < PORT_TUNE_N; i++) {
        if (i == 7) { /* second line: the Scroll layer's curve (SM onwards) and HOLD */
            put(&l, OUT_TIMEOUT_MS);
            lb_reset(&l);
            lb_str(&l, "+STICKTUNE:");
        }
        lb_char(&l, ' ');
        lb_str(&l, port_tune_names[i]);
        lb_char(&l, '=');
        lb_dec(&l, v[i]);
    }
    put(&l, OUT_TIMEOUT_MS);
    ok();
}

/* AT+CONTROLS (controls.md "Console"): read-only here; the setting commands come with their drivers. */
static void cmd_controls(const cmd_t *c, unsigned argc, char **argv)
{
    (void)c, (void)argc, (void)argv;
    port_controls_t s;
    port_controls(&s);
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "+CONTROLS: pads=");
    for (unsigned p = 0; p < 4; p++)
        lb_char(&l, (s.pads >> p) & 1u ? '1' : '0');
    lb_str(&l, " stick=");
    lb_dec(&l, s.stick);
    lb_str(&l, " accel=");
    lb_dec(&l, s.accel);
    lb_str(&l, " profile=");
    lb_dec(&l, s.profile);
    lb_str(&l, " ansi=");
    lb_dec(&l, s.ansi);
    lb_str(&l, " natural_scroll=");
    lb_dec(&l, s.natural_scroll);
    lb_str(&l, " natural_pointing=");
    lb_dec(&l, s.natural_pointing);
    put(&l, OUT_TIMEOUT_MS);
    ok();
}
#endif

#if IK_CONSOLE_BT
/* bluetooth.md and power.md "Console" */
static void cmd_btstat(const cmd_t *c, unsigned argc, char **argv)
{
    (void)c, (void)argc, (void)argv;
    port_bt_t b;
    port_bt_stat(&b);
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "+BTSTAT: present=");
    lb_dec(&l, (uint32_t)b.present);
    lb_str(&l, " version=");
    lb_str(&l, b.version);
    lb_str(&l, " output=");
    lb_str(&l, b.output);
    lb_str(&l, " link=");
    lb_str(&l, b.link);
    lb_str(&l, " mask=");
    if (b.mask < 0)
        lb_str(&l, "?");
    else
        lb_hex(&l, (uint32_t)b.mask, 1);
    lb_str(&l, " passkey=");
    lb_dec(&l, (uint32_t)b.passkey);
    lb_str(&l, " rx_frames=");
    lb_dec(&l, b.rx_frames);
    lb_str(&l, " rx_dropped=");
    lb_dec(&l, b.rx_dropped);
    lb_str(&l, " rx_errors=");
    lb_dec(&l, b.rx_errors);
    lb_str(&l, " cmd_timeouts=");
    lb_dec(&l, b.cmd_timeouts);
    put(&l, OUT_TIMEOUT_MS);
    ok();
}

static void cmd_btaddr(const cmd_t *c, unsigned argc, char **argv)
{
    (void)c, (void)argc, (void)argv;
    uint8_t a[6];
    if (port_bt_addr(a)) {
        error("not present");
        return;
    }
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "+BTADDR: ");
    for (int i = 5; i >= 0; i--) {
        lb_hex(&l, a[i], 2);
        if (i)
            lb_char(&l, ':');
    }
    put(&l, OUT_TIMEOUT_MS);
    ok();
}

/* <USB|1..4> (or ALL for unpair) -> 0..4, 0 = USB / all; -1 bad */
static int bt_arg(const char *s, const char *zero)
{
    if (eq_nocase(s, zero))
        return 0;
    if (s[0] >= '1' && s[0] <= '4' && !s[1])
        return s[0] - '0';
    return -1;
}

static void bt_run(const cmd_t *c, port_bt_op op, int n)
{
    if (n < 0) {
        usage(c);
        return;
    }
    if (port_bt_op_run(op, (unsigned)n)) {
        error("refused");
        return;
    }
    ok();
}

static void cmd_bt(const cmd_t *c, unsigned argc, char **argv) { (void)argc, bt_run(c, PORT_BT_SELECT, bt_arg(argv[0], "USB")); }
static void cmd_btpair(const cmd_t *c, unsigned argc, char **argv)
{
    (void)argc;
    int n = bt_arg(argv[0], "-");
    bt_run(c, PORT_BT_PAIR, n == 0 ? -1 : n);
}
static void cmd_btunpair(const cmd_t *c, unsigned argc, char **argv) { (void)argc, bt_run(c, PORT_BT_UNPAIR, bt_arg(argv[0], "ALL")); }

static void cmd_btrssi(const cmd_t *c, unsigned argc, char **argv)
{
    (void)c, (void)argc, (void)argv;
    if (port_bt_op_run(PORT_BT_RSSI, 0)) {
        error("not present");
        return;
    }
    int dbm = 0;
    for (unsigned i = 0; i < 50 && !port_bt_rssi(&dbm); i++)
        port_sleep_ms(10);
    if (!port_bt_rssi(&dbm)) {
        error("no reply");
        return;
    }
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "+BTRSSI: ");
    lb_sdec(&l, dbm);
    put(&l, OUT_TIMEOUT_MS);
    ok();
}

static void power_line(void)
{
    port_power_t p;
    port_power(&p);
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "+POWER: vbus=");
    lb_dec(&l, (uint32_t)p.vbus);
    lb_str(&l, " batt_cv=");
    if (p.have)
        lb_dec(&l, p.cv);
    else
        lb_str(&l, "none");
    lb_str(&l, " band=");
    lb_str(&l, p.band);
    lb_str(&l, " samples_m=");
    lb_dec(&l, p.m);
    lb_str(&l, " age_ms=");
    lb_dec(&l, p.age_ms);
    put(&l, OUT_TIMEOUT_MS);
    ok();
}

static void cmd_power(const cmd_t *c, unsigned argc, char **argv)
{
    (void)c, (void)argc, (void)argv;
    power_line();
}

static void cmd_batt(const cmd_t *c, unsigned argc, char **argv)
{
    (void)c, (void)argc, (void)argv;
    port_power_measure();
    port_sleep_ms(40); /* 10 ms settling plus the conversions, stepped by the main loop */
    power_line();
}
#endif

#if IK_CONSOLE_EEWRITE
/* AT+EEWRITE=<off>,<hex bytes>: 1-16 bytes into our EEPROM area only (eeprom.md "Writing"); the guards are in
 * eeprom.c, the presence gate in the port. */
static void cmd_eewrite(const cmd_t *c, unsigned argc, char **argv)
{
    (void)argc;
    uint32_t off;
    uint8_t data[IK_EE_CHUNK];
    unsigned n = 0;
    const char *h = argv[1];
    if (parse_hex(argv[0], &off) || off > 0xFFFFu) {
        usage(c);
        return;
    }
    for (; h[0] && h[1] && n < IK_EE_CHUNK; h += 2) {
        int hi = hexval(h[0]), lo = hexval(h[1]);
        if (hi < 0 || lo < 0)
            break;
        data[n++] = (uint8_t)(hi << 4 | lo);
    }
    if (n == 0 || *h) {
        usage(c);
        return;
    }
    if (bus_lease(TOP_EEWRITE))
        return;
    ik_ee_status st = (ik_ee_status)port_ee_write((uint16_t)off, data, n);
    if (st != IK_EE_OK) {
        error(ik_ee_status_text(st));
        return;
    }
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "+EEWRITE: off=0x");
    lb_hex(&l, off, 4);
    lb_str(&l, " n=");
    lb_dec(&l, n);
    put(&l, OUT_TIMEOUT_MS);
    ok();
}

static void cmd_store(const cmd_t *c, unsigned argc, char **argv)
{
    (void)c, (void)argc, (void)argv;
    port_store_t s;
    port_store(&s);
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "+STORE: writes=");
    lb_dec(&l, (uint32_t)s.writes);
    lb_str(&l, " stopped=");
    lb_dec(&l, (uint32_t)s.stopped);
    if (s.stopped) {
        lb_str(&l, " (");
        lb_str(&l, s.stop_reason);
        lb_char(&l, ')');
    }
    lb_str(&l, " saves=");
    lb_dec(&l, s.saves);
    lb_str(&l, " failed=");
    lb_dec(&l, s.failures);
    lb_str(&l, " last=");
    lb_str(&l, s.last);
    lb_str(&l, " load_error=");
    lb_dec(&l, (uint32_t)s.load_error);
    lb_str(&l, " stored=");
    for (unsigned p = 0; p < 4; p++) {
        if (p)
            lb_char(&l, ',');
        if (s.valid[p]) {
            lb_char(&l, s.slot[p] ? 'B' : 'A');
            lb_dec(&l, s.gen[p]);
        } else {
            lb_char(&l, '-');
        }
    }
    lb_str(&l, " pending=");
    for (unsigned p = 0; p < 4; p++)
        lb_char(&l, (s.pending >> p) & 1u ? '1' : '0');
    put(&l, OUT_TIMEOUT_MS);
    ok();
}
#endif

/* ------------------------------------------------------------------------------------------ leaving/tests */

static void cmd_boot(const cmd_t *c, unsigned argc, char **argv)
{
    (void)c, (void)argc, (void)argv;
    ok();
    port_sleep_ms(EXIT_PAUSE_MS);
    port_enter_updater();
}

static void cmd_reset(const cmd_t *c, unsigned argc, char **argv)
{
    (void)c, (void)argc, (void)argv;
    ok();
    port_sleep_ms(EXIT_PAUSE_MS);
    port_restart();
}

static void cmd_failtest(const cmd_t *c, unsigned argc, char **argv)
{
    (void)argc;
    static const struct {
        const char *name;
        port_failtest_t which;
    } cases[] = {
        {"HANG", FAILTEST_HANG}, {"FAULT", FAILTEST_FAULT}, {"LOCKUP", FAILTEST_LOCKUP}, {"USB", FAILTEST_USB}};
    for (unsigned i = 0; i < sizeof cases / sizeof cases[0]; i++) {
        if (eq_nocase(argv[0], cases[i].name)) {
            ok();
            port_sleep_ms(EXIT_PAUSE_MS);
            port_failtest(cases[i].which);
            return;
        }
    }
    usage(c);
}

static const cmd_t commands[] = {
    {"HELP", "AT+HELP", "list commands", cmd_help, 0, 0},
    {"INFO", "AT+INFO", "chip, reset and protection state", cmd_info, 0, 0},
    {"DUMP", "AT+DUMP=<addr>,<len>", "hex dump of flash, system memory or RAM, with CRC-32", cmd_dump, 2, 2},
#if IK_CONSOLE_MATRIX
    {"MATRIX", "AT+MATRIX", "debounced matrix, one hex word per row (bit = column)", cmd_matrix, 0, 0},
    {"GPIO", "AT+GPIO", "read-only: GPIO A/B/C registers and the last raw matrix scan", cmd_gpio, 0, 0},
    {"CONTROLS", "AT+CONTROLS", "pads, stick, accel, profile, ANSI mode, natural scroll/pointing", cmd_controls, 0, 0},
    {"STICKINFO", "AT+STICKINFO", "pointing-stick state and statistics (clears max_m)", cmd_stickinfo, 0, 0},
    {"STICKRAW", "AT+STICKRAW=<ms>", "print each stick packet (dx,dy) for 1-10000 ms", cmd_stickraw, 1, 1},
    {"STICKRESET", "AT+STICKRESET", "power-cycle and re-initialize the stick", cmd_stickreset, 0, 0},
    {"STICKTUNE", "AT+STICKTUNE[=<name>,<n>|=DEFAULT]",
     "show or set a pointer-curve parameter (RAM only)", cmd_sticktune, 0, 2},
#endif
#if IK_CONSOLE_BUS || IK_CONSOLE_EEREAD
    {"I2CLEASE", "AT+I2CLEASE=<ms>", "lease the pad bus for ms (decimal); 0 releases", cmd_lease, 1, 1},
#endif
#if IK_CONSOLE_BUS
    {"SCAN", "AT+SCAN=PB9,PB8", "probe I2C addresses 0x08-0x77", cmd_scan, 2, 2},
    {"READ", "AT+READ=PB9,PB8,<addr>,<n>", "read n (1-20 hex) bytes from a device", cmd_read, 4, 4},
    {"WRRD", "AT+WRRD=PB9,PB8,<addr>,<reg>,<n>", "select a register, read n bytes", cmd_wrrd, 5, 5},
#endif
#if IK_CONSOLE_BUS || IK_CONSOLE_EEREAD
    {"EEREAD", "AT+EEREAD=PB9,PB8,<addr>,<off>,<n>", "2-byte memory address, read n bytes", cmd_eeread, 5, 5},
#endif
#if IK_CONSOLE_BT
    {"BTSTAT", "AT+BTSTAT", "Bluetooth link state and counters", cmd_btstat, 0, 0},
    {"BTADDR", "AT+BTADDR", "the nRF52's Bluetooth address", cmd_btaddr, 0, 0},
    {"BT", "AT+BT=<USB|1..4>", "select the output (as the controls)", cmd_bt, 1, 1},
    {"BTPAIR", "AT+BTPAIR=<1..4>", "pair a slot (as the controls)", cmd_btpair, 1, 1},
    {"BTUNPAIR", "AT+BTUNPAIR=<1..4|ALL>", "delete a slot's bond, or all", cmd_btunpair, 1, 1},
    {"BTRSSI", "AT+BTRSSI", "signal strength of the current link", cmd_btrssi, 0, 0},
    {"POWER", "AT+POWER", "VBUS and the last battery measurement", cmd_power, 0, 0},
    {"BATT", "AT+BATT", "measure the battery now (without VBUS) and show it", cmd_batt, 0, 0},
#endif
#if IK_CONSOLE_EEWRITE
    {"EEWRITE", "AT+EEWRITE=<off>,<hex bytes>", "write 1-16 bytes in 0x3C00-0x5A8F (presence)", cmd_eewrite, 2, 2},
    {"STORE", "AT+STORE", "profile storage state", cmd_store, 0, 0},
#endif
    {"BOOT", "AT+BOOT", "enter PFU's updater", cmd_boot, 0, 0},
    {"RESET", "AT+RESET", "restart this image", cmd_reset, 0, 0},
    {"RST", "AT+RST", "restart this image", cmd_reset, 0, 0},
    {"FAILTEST", "AT+FAILTEST=<HANG|FAULT|LOCKUP|USB>", "trigger a failsafe path; ends in the updater",
     cmd_failtest, 1, 1},
};
#define NCOMMANDS (sizeof commands / sizeof commands[0])

static void cmd_help(const cmd_t *c, unsigned argc, char **argv)
{
    (void)c, (void)argc, (void)argv;
    ik_line l;
    lb_reset(&l);
    lb_str(&l, "+HELP: AT presence check");
    put(&l, OUT_TIMEOUT_MS);
    for (unsigned i = 0; i < NCOMMANDS; i++) {
        lb_reset(&l);
        lb_str(&l, "+HELP: ");
        lb_str(&l, commands[i].syntax);
        lb_char(&l, ' ');
        lb_str(&l, commands[i].help);
        put(&l, OUT_TIMEOUT_MS);
    }
    ok();
}

/* ------------------------------------------------------------------------------------------- dispatcher */

static int is_space(char c) { return c == ' '; }

/* Copies s[b..e) into buf without surrounding spaces, NUL-terminated; returns the copy. */
static char *trimmed(const char *s, size_t b, size_t e, char **buf)
{
    while (b < e && is_space(s[b]))
        b++;
    while (e > b && is_space(s[e - 1]))
        e--;
    char *out = *buf;
    for (size_t i = b; i < e; i++)
        *(*buf)++ = s[i];
    *(*buf)++ = '\0';
    return out;
}

void console_exec(const char *s, size_t n)
{
    char store[IK_CONSOLE_LINE_MAX + MAX_ARGS + 4];
    char *sp = store;
    size_t b = 0, e = n;

    while (b < e && is_space(s[b]))
        b++;
    while (e > b && is_space(s[e - 1]))
        e--;
    if (b == e)
        return; /* blank line: ignored like an empty one */
    if (e - b < 2 || upper(s[b]) != 'A' || upper(s[b + 1]) != 'T') {
        error("not an AT command");
        return;
    }
    if (e - b == 2) {
        ok();
        return;
    }
    if (s[b + 2] != '+') {
        error("unknown command");
        return;
    }
    size_t vb = b + 3, eqpos = vb;
    while (eqpos < e && s[eqpos] != '=')
        eqpos++;
    const char *verb = trimmed(s, vb, eqpos, &sp);
    const cmd_t *c = 0;
    for (unsigned i = 0; i < NCOMMANDS; i++)
        if (eq_nocase(verb, commands[i].verb))
            c = &commands[i];
    if (!c) {
        error("unknown command");
        return;
    }

    char *argv[MAX_ARGS];
    unsigned argc = 0;
    if (eqpos < e) {
        size_t ab = eqpos + 1;
        for (;;) {
            size_t ae = ab;
            while (ae < e && s[ae] != ',')
                ae++;
            if (argc == MAX_ARGS) {
                usage(c);
                return;
            }
            argv[argc] = trimmed(s, ab, ae, &sp);
            if (!argv[argc][0]) { /* empty argument */
                usage(c);
                return;
            }
            argc++;
            if (ae == e)
                break;
            ab = ae + 1;
        }
    }
    if (argc < c->min_args || argc > c->max_args) {
        usage(c);
        return;
    }
    c->run(c, argc, argv);
}

/* ------------------------------------------------------------------------------------- line discipline */

static char line[IK_CONSOLE_LINE_MAX];
static size_t line_len;
static int line_too_long;

void console_init(void)
{
    line_len = 0;
    line_too_long = 0;
#if IK_CONSOLE_BUS || IK_CONSOLE_EEREAD
    lease_until = 0;
#endif
}

void console_rx(uint8_t byte)
{
    if (byte == '\r' || byte == '\n') {
        if (line_too_long)
            error("line too long");
        else if (line_len)
            console_exec(line, line_len);
        line_len = 0;
        line_too_long = 0;
        return;
    }
    if (byte < 0x20 || byte > 0x7E)
        return;
    if (line_len < IK_CONSOLE_LINE_MAX)
        line[line_len++] = (char)byte;
    else
        line_too_long = 1;
}

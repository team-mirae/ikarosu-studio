/* What the console needs from the system (implemented by the firmware in main.c, by a fake in host tests). */
#ifndef IK_PORT_H
#define IK_PORT_H

#include <stddef.h>
#include <stdint.h>

/* Queues one whole line (CR LF added) for the host, waiting at most timeout_ms for room while keeping the
 * system serviced. All or nothing: 0 = queued, -1 = dropped. A line is never cut short. */
int port_write_line(const char *s, size_t n, uint32_t timeout_ms);

/* Waits about ms milliseconds while keeping the system serviced (USB, watchdog) and output flowing. */
void port_sleep_ms(uint32_t ms);

uint64_t port_now_ms(void);

/* One volatile byte read of the chip's address space; only called for ranges the console has checked. */
uint8_t port_read8(uint32_t addr);

typedef struct {
    const char *version;
    uint8_t uid[12];
    uint32_t flash_kib;
    uint32_t vtor;
    uint32_t rcc_csr;
    int own_watchdog;
    uint32_t optr, pcrop1sr, pcrop1er, wrp1ar, wrp1br;
    uint32_t handoff_a, handoff_b;
    uint8_t app_record[16];
} port_info_t;

void port_info(port_info_t *out);

/* Debounced matrix rows 0-6 (keyboard firmware only). */
void port_matrix(uint16_t rows[7]);

/* Controls state (keyboard firmware only; controls.md "Console"). */
typedef struct {
    uint8_t pads; /* bit 0 SL, 1 FL, 2 FR, 3 SR */
    uint8_t stick, profile;
    uint8_t accel, ansi, natural_scroll, natural_pointing;
} port_controls_t;
void port_controls(port_controls_t *c);

/* Pointing stick (keyboard firmware only; stick.md "Console"). */
typedef struct {
    const char *state;
    int id; /* -1 unknown */
    unsigned attempts, packets, dropped, errors, interval_ms, max_m;
    unsigned edges, bytes, send_fail; /* diagnostics */
    const char *fail;
    int fail_byte, last_byte; /* -1 none */
    const uint8_t *seen;      /* bytes after FF and F4 */
    unsigned seen_n;
    unsigned taps;
} port_stick_t;
void port_stick_info(port_stick_t *s); /* reading clears max_m */
void port_stick_raw(int on);           /* start or stop capturing raw packets */
int port_stick_raw_get(int *dx, int *dy); /* 1 = one captured packet returned */
void port_stick_reset(void);

/* Pointer tuning (AT+STICKTUNE), RAM only. Values as in firmware/keyboard/pointer.h. */
#define PORT_TUNE_N 14
extern const char *const port_tune_names[PORT_TUNE_N]; /* FS M DZ FINE EXP KNEE WIDTH SM HOLD SDZ SFINE SEXP SKNEE SWIDTH */
void port_stick_tune_get(uint32_t v[PORT_TUNE_N]);
int port_stick_tune_set(const uint32_t v[PORT_TUNE_N]); /* 0 = applied; -1 = out of range, nothing changed */
void port_stick_tune_default(void);           /* re-initialization: drives PA1 and the PS/2 lines */

/* Read-only GPIO state for AT+GPIO (keyboard firmware only): ports A, B, C, and the last raw matrix scan. */
typedef struct {
    uint32_t idr[3], moder[3], pupdr[3], otyper[3], odr[3];
    uint16_t raw[7];
} port_gpio_t;
void port_gpio(port_gpio_t *g);

/* Profile storage state for AT+STORE (keyboard firmware only). */
typedef struct {
    int writes, stopped, load_error;
    const char *stop_reason, *last;
    unsigned saves, failures;
    uint8_t valid[4], slot[4], pending;
    uint32_t gen[4];
} port_store_t;
void port_store(port_store_t *s);

/* AT+EEWRITE (keyboard firmware only): returns an ik_ee_status (i2c/eeprom.h). */
int port_ee_write(uint16_t off, const uint8_t *data, unsigned n);

/* Bluetooth and power (keyboard firmware only; bluetooth.md and power.md "Console"). */
typedef struct {
    int present, mask, passkey;
    const char *version, *output, *link;
    uint32_t rx_frames, rx_dropped, rx_errors, cmd_timeouts;
} port_bt_t;
void port_bt_stat(port_bt_t *s);
int port_bt_addr(uint8_t a[6]);            /* 0 = known */
typedef enum { PORT_BT_SELECT, PORT_BT_PAIR, PORT_BT_UNPAIR, PORT_BT_RSSI } port_bt_op;
int port_bt_op_run(port_bt_op op, unsigned n); /* 0 done; -1 refused or not present */
int port_bt_rssi(int *dbm);                /* 1 = a reply arrived */
typedef struct {
    int vbus, have;
    unsigned cv, m;
    const char *band;
    uint32_t age_ms;
} port_power_t;
void port_power(port_power_t *p);
void port_power_measure(void);

/* Never return. Called after OK has been written and about 100 ms have passed. */
void port_enter_updater(void);
void port_restart(void);

typedef enum { FAILTEST_HANG, FAILTEST_FAULT, FAILTEST_LOCKUP, FAILTEST_USB } port_failtest_t;
/* Called after OK has been written. HANG, FAULT and LOCKUP never return; USB returns. */
void port_failtest(port_failtest_t which);

#endif

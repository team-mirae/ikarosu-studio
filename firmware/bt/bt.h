/*
 * Bluetooth link to the nRF52 on USART2 (docs/spec/bluetooth.md). Portable: the byte transport and PB6 are the
 * port functions below (bt_stm32.c on hardware, the host tests' emulator otherwise). Everything is stepped from the
 * main loop; nothing here waits.
 */
#ifndef IK_BT_H
#define IK_BT_H

#include <stdbool.h>
#include <stdint.h>

#define BT_FRAME_MAX 36u   /* sync + len + up to 34 */
#define BT_CMDQ 8u
#define BT_HELD_MAX 32u    /* keys held at once, in press order */

/* Port: queue one whole frame for transmission (0), or refuse it whole (-1). */
int bt_port_tx(const uint8_t *frame, unsigned n);
/* Port: PB6 low (1) or released (0). */
void bt_port_pb6(int low);

typedef enum { BT_PH_PB6, BT_PH_WAIT, BT_PH_QUERY, BT_PH_RUN } ik_bt_phase;

typedef struct {
    uint8_t b[8];
    uint8_t n;
    uint8_t expect;   /* reply cmd awaited: 0x03, 0x04, 0x65 (mask), 0 none */
    uint16_t gap_ms;  /* wait after a command without reply */
    uint8_t retries;
} ik_bt_cmd;

typedef struct {
    /* receive parser */
    uint8_t rx[BT_FRAME_MAX];
    unsigned rx_n;
    uint64_t rx_last_ms;

    /* start-up */
    ik_bt_phase phase;
    uint64_t phase_at, query_from, next_query;

    /* nRF52 */
    bool present;
    char version[5];
    uint8_t addr[6];
    int mask;            /* -1 unknown */
    bool need_route;     /* step 7 waits for the mask */

    /* output and link */
    uint8_t output;      /* 0 USB, 1-4 slot */
    uint8_t slot;        /* slot of the last 01 00 / 01 02 sent */
    uint8_t last_slot;   /* for Pair (current); 0 none */
    bool connected, advertising, pairing, passkey;
    uint64_t pair_until, passkey_last, reconnect_at, connected_at;

    /* command queue, one in flight */
    ik_bt_cmd q[BT_CMDQ];
    unsigned q_head, q_n;
    bool inflight;
    uint64_t sent_at;
    uint64_t hold_until; /* no command before this (gap, erase waits) */

    /* HID over Bluetooth */
    uint8_t held[BT_HELD_MAX];
    unsigned nheld;
    uint8_t kbd_sent[8];
    bool kbd_owed;
    uint64_t kbd_at;
    uint8_t buttons_sent;
    int32_t acc_x, acc_y, acc_w, acc_p;
    uint64_t mouse_at;
    uint16_t consumer_sent, system_sent;

    /* battery */
    bool vbus;
    uint16_t batt_cv;    /* 0 = not measured */
    int band_sent;       /* -1 none */

    /* counters */
    uint32_t rx_frames, rx_dropped, rx_errors, cmd_timeouts;
    int8_t rssi;
    bool rssi_valid;
} ik_bt;

void ik_bt_init(ik_bt *bt, uint64_t now);
void ik_bt_rx(ik_bt *bt, uint8_t byte, uint64_t now);
void ik_bt_rx_error(ik_bt *bt);
void ik_bt_step(ik_bt *bt, uint64_t now);

/* Controls (bluetooth.md "Controls"). which: 0 = USB, 1-4 = slot. Pair n: 0 = current. Returns -1 if refused. */
void ik_bt_select(ik_bt *bt, unsigned which, uint64_t now);
int ik_bt_pair(ik_bt *bt, unsigned n, uint64_t now);
/* Console only: 1-4, or 0 = all. */
void ik_bt_unpair(ik_bt *bt, unsigned n);
void ik_bt_rssi_query(ik_bt *bt);

/* Battery state from power.c: vbus present, latest measurement in centivolts (0 none). */
void ik_bt_battery(ik_bt *bt, bool vbus, uint16_t cv);

/* True while key reports go to Bluetooth (output is a slot). */
static inline bool ik_bt_output_is_bt(const ik_bt *bt) { return bt->output != 0; }
/* Whether a slot's link is up (reports go out). */
static inline bool ik_bt_ready(const ik_bt *bt) { return bt->output && bt->connected; }

/* HID. ik_bt_keyboard takes one NKRO report (modifiers + bitmap of usages 0x00-0xA7) in order; returns false if it
 * must be offered again later (pacing). */
bool ik_bt_keyboard(ik_bt *bt, const uint8_t *nkro, unsigned nkro_len, uint64_t now);
void ik_bt_mouse(ik_bt *bt, uint8_t buttons, int32_t dx, int32_t dy, int32_t wheel, int32_t pan, uint64_t now);
void ik_bt_consumer(ik_bt *bt, uint16_t usage);
void ik_bt_system(ik_bt *bt, uint16_t usage);
/* Everything released on Bluetooth (before the output leaves it). */
void ik_bt_release_all(ik_bt *bt);

/* Passkey entry: true while key presses go to the nRF52 instead of reports. */
static inline bool ik_bt_passkey_active(const ik_bt *bt) { return bt->passkey; }
void ik_bt_passkey_key(ik_bt *bt, uint16_t usage, uint64_t now);

/* Battery bands (power.md): 0 very low, 1 low, 2 mid, 3 full, 4 USB. */
int ik_batt_band(bool vbus, uint16_t cv);
/* m = mean of the middle eight of ten 10-bit samples; centivolts. */
unsigned ik_batt_m(const uint16_t s[10]);
uint16_t ik_batt_cv(unsigned m);

#endif

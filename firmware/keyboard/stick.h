/*
 * Pointing-stick driver, portable part (docs/spec/stick.md): power and start-up sequence, initialization, packet
 * assembly and resynchronisation, validity filter, orientation, absent-stick retries and statistics. Stepped from
 * the main loop; never waits longer than one PS/2 command. The pin-level PS/2 link is behind stick_hw_* (the
 * firmware's ps2_stm32.c, or a simulation in the host tests).
 */
#ifndef IK_STICK_H
#define IK_STICK_H

#include <stdbool.h>
#include <stdint.h>

/* ---- provided by the hardware layer ---- */
void stick_hw_power(bool on);         /* PA1 low = on; off also releases both lines and stops reception */
void stick_hw_rx(bool on);            /* edge interrupt on/off; on also clears the frame and queue */
int stick_hw_send(uint8_t b);         /* one host-to-device frame, bounded (~17 ms); 0 = sent and acknowledged */
bool stick_hw_get(uint8_t *b, uint64_t *t_ms); /* next received byte and its arrival time */
uint32_t stick_hw_frame_errors(void); /* running count of receive frame errors */
/* Diagnostics: falling edges seen by the interrupt, valid bytes received, and the stage at which the last send
 * failed (0 none, 1 no first clock, 2 a data-bit edge late, 3 no ack). */
uint32_t stick_hw_edges(void);
uint32_t stick_hw_bytes(void);
unsigned stick_hw_send_fail(void);
bool stick_hw_overflowed(void);       /* the receive queue overflowed since the last call */

typedef enum {
    STICK_OFF,      /* not started yet */
    STICK_POWERING, /* power-on wait (1.2 s), input discarded */
    STICK_RESET,    /* FF sent: FA, AA, ID */
    STICK_ENABLE,   /* F4 sent: FA */
    STICK_SETTLE,   /* 100 ms discard */
    STICK_READY,
    STICK_REENABLE, /* self-reset seen: F4 sent again */
    STICK_COOLDOWN, /* powered off between attempts (500 ms) */
    STICK_ABSENT,   /* powered off; one attempt every 10 s */
} ik_stick_state;

typedef struct {
    ik_stick_state state;
    uint64_t t0;         /* when the current state's wait started */
    uint8_t step;        /* within STICK_RESET: 0 FA, 1 AA, 2 ID */
    uint8_t cmd;         /* last command sent, for FE resends */
    uint8_t resends;
    uint8_t attempts;    /* failed attempts in the current series */
    int16_t id;          /* device ID, -1 unknown */

    uint8_t pkt[3];
    uint8_t pkt_n;
    uint64_t pkt_t;      /* arrival of the previous byte of the packet */

    uint32_t err_base;   /* frame-error count at the start of the storm window */
    uint64_t err_t;
    uint64_t edge_t;     /* last valid byte (storm: errors with no valid byte) */

    /* statistics (AT+STICKINFO) */
    uint32_t packets, dropped, total_attempts;
    bool tap;            /* the stick's own button (press-to-select tap) is down */
    uint32_t taps;       /* tap presses seen (AT+STICKINFO) */
    uint8_t fail;      /* why the last attempt failed: STICK_FAIL_* */
    int16_t fail_byte; /* the unexpected byte, if any; -1 none */
    int16_t last_byte; /* last byte received during start-up; -1 none */
    uint8_t seen[12];  /* bytes received after FF and F4 in the latest attempt */
    uint8_t seen_n;
    uint32_t max_m;
    uint64_t last_pkt_t;
    uint16_t intervals[16];
    uint8_t iv_n, iv_i;
} ik_stick;

/* Motion callback: one accepted packet, in pointer terms (+x right, +y towards the user). */
typedef void (*ik_stick_motion_fn)(int32_t x, int32_t y, uint64_t now);

void ik_stick_init(ik_stick *s);
/* Powers the stick and starts it (call once USB and the watchdog are up). */
void ik_stick_start(ik_stick *s, uint64_t now);
/* One main-loop step: replies, timeouts, packets. */
void ik_stick_step(ik_stick *s, uint64_t now, ik_stick_motion_fn motion);
/* Re-initialization (stick.md "Re-initialization"): power off, 500 ms, the start-up sequence. */
void ik_stick_reinit(ik_stick *s, uint64_t now);

/* Median interval between the recent packets, ms; 0 if unknown. */
unsigned ik_stick_interval_ms(const ik_stick *s);
const char *ik_stick_state_name(ik_stick_state st);

/* Decodes a 3-byte packet into the stick's own (dx, dy). False if it fails the validity filter. */
bool ik_stick_decode(const uint8_t p[3], int32_t *dx, int32_t *dy);

/* Tap hook: the stick's own button (packet byte 0 bit 0, a press-to-select tap) went down or up. Released when the
 * stick is powered off or re-initialized. (stick.md "The stick's own buttons", user's decision 2026-12-11.) */
extern void (*ik_stick_tap_hook)(bool down);

/* Raw packet hook for AT+STICKRAW: called with each accepted packet's (dx, dy) in the stick's frame. */
extern void (*ik_stick_raw_hook)(int32_t dx, int32_t dy);

enum { STICK_FAIL_NONE, STICK_FAIL_SEND, STICK_FAIL_NO_FA, STICK_FAIL_BAD_FA, STICK_FAIL_NO_AA, STICK_FAIL_FC,
       STICK_FAIL_ENABLE, STICK_FAIL_STORM };
const char *ik_stick_fail_name(unsigned f);

#define STICK_POWER_WAIT_MS 1200u
#define STICK_REPLY_MS 25u
#define STICK_SELFTEST_MS 1000u
#define STICK_SETTLE_MS 100u
#define STICK_ENABLE_WAIT_MS 100u
#define STICK_COOLDOWN_MS 500u
#define STICK_RETRY_MS 10000u
#define STICK_ATTEMPTS 3u
#define STICK_PACKET_GAP_MS 5u
#define STICK_LIMIT 80

#endif

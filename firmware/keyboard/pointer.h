/*
 * Pointer motion from the stick: deflection -> speed (sensitivity level, acceleration curve), the Scroll layer,
 * natural scrolling and pointing, and fractional-remainder carrying (docs/spec/controls.md). Portable.
 *
 * The stick driver hands each movement report to ik_pointer_input() as (dx, dy) in the HID sense: +x right, +y
 * towards the user (pointer down). ik_pointer_tick() then emits whole counts for the elapsed time.
 *
 * Acceleration curve (controls.md "Pointer acceleration", user's shape 2026-12-11: very slow, then a rapid rise,
 * then a plateau), with r the deflection, t the dead zone and x = (r - t) / (1 - t):
 *   r <= t: 0
 *   S = smoothstep((r - (knee - width / 2)) / width)        0 below the rise, 1 on the plateau
 *   curve = fine * x^exp * (1 - S) + S                       fraction of the top speed M
 * The Scroll layer has its own curve of the same shape (s_dz, s_fine, s_exp, s_knee, s_width) in notches/s up to
 * s_top (user's request 2026-12-11), on the same deflection r.
 * The curves are tabulated (257 points) whenever the parameters change; the table uses no floating point at run time.
 *
 * With acceleration off (user's decision 2026-12-11) the stick uses the first build's curve instead, fixed and not
 * tunable: mousemaster's (controls.md "Acceleration off"), full scale 45, top speed 1,200 counts/s, scroll 20 per
 * mille of the pointer speed: fine = 0.25 x^2.2, k = min(1, (r - 0.06) / 0.69), curve = min(1, fine + (1 - fine(0.75)) k^5).
 */
#ifndef IK_POINTER_H
#define IK_POINTER_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t level;       /* sensitivity 1-10 */
    bool accel;          /* on: the tuned curve; off: the first build's (mousemaster) curve */
    bool scroll;         /* Scroll layer active */
    bool natural_scroll; /* reverse scrolling (current profile) */
    bool natural_point;  /* reverse pointing (current profile) */
} ik_pointer_cfg;

typedef struct {
    int32_t full_scale; /* report magnitude that means deflection 1 */
    int32_t top_speed;  /* M: counts/s at level 5 on the plateau */
    uint16_t dz;        /* dead zone t, per mille of full scale */
    uint16_t fine;      /* slow-region speed scale, per mille of M */
    uint16_t fine_exp;  /* slow-region exponent, x1000 */
    uint16_t knee;      /* centre of the rise, per mille */
    uint16_t width;     /* width of the rise, per mille */
    uint16_t s_top;     /* Scroll layer: plateau speed, notches/s */
    uint16_t hold_ms;   /* a report's velocity holds this long unless a newer one replaces it */
    uint16_t s_dz, s_fine, s_exp, s_knee, s_width; /* Scroll layer: its own curve, same shape and units as above */
} ik_pointer_params;

/* The user's tuning, saved 2026-12-11 (DECISIONS.md D-CURVE). */
#define IK_POINTER_DEFAULTS {80, 1680, 60, 100, 1300, 700, 360, 24, 15, 60, 250, 1000, 600, 500}

/* The first build's curve (acceleration off). */
#define IK_ORIGINAL_FULL_SCALE 45
#define IK_ORIGINAL_TOP_SPEED 1200
#define IK_ORIGINAL_SCROLL 20

typedef struct {
    ik_pointer_params p;
    uint32_t curve[257]; /* curve(i / 256) in Q16 */
    uint32_t orig[257];  /* the first build's curve, in Q16 */
    uint32_t scurve[257]; /* the Scroll layer's curve, in Q16 */
    int64_t sx, sy;      /* current scroll velocity, notches/s in Q16, same sense as vx, vy */
    bool orig_mode;      /* the current motion was computed with the first build's curve */
    int64_t vx, vy;      /* current velocity, counts/s in Q16, HID sense, before natural/scroll mapping */
    uint64_t last_input; /* ms */
    uint64_t last_tick;  /* ms */
    bool moving;
    bool was_scroll;
    int64_t acc[2];      /* remainders, counts in Q16 * 1000 (x / wheel, y / pan) */
} ik_pointer;

typedef struct {
    int8_t x, y, wheel, pan;
} ik_pointer_out;

/* Range checks for tuning. 0 = valid. */
int ik_pointer_params_check(const ik_pointer_params *p);

void ik_pointer_init(ik_pointer *pt, const ik_pointer_params *p);
/* New parameters (live tuning): rebuilds the curve and drops any motion. -1 if invalid (nothing changes). */
int ik_pointer_set_params(ik_pointer *pt, const ik_pointer_params *p);

/* The curve at deflection r (double, for tables and tests): fraction of M, 0..1. */
double ik_pointer_curve(const ik_pointer_params *p, double r);
/* The Scroll layer's curve at deflection r: fraction of s_top, 0..1. */
double ik_pointer_scroll_curve(const ik_pointer_params *p, double r);
/* The first build's curve at deflection r: fraction of its top speed, 0..1. */
double ik_pointer_curve_original(double r);

/* One stick movement report at time now. */
void ik_pointer_input(ik_pointer *pt, const ik_pointer_cfg *cfg, int32_t dx, int32_t dy, uint64_t now);

/* Counts for the time since the last tick. Returns true if any field is non-zero. Counts that do not fit in a
 * report stay in the remainder for the next tick. */
bool ik_pointer_tick(ik_pointer *pt, const ik_pointer_cfg *cfg, uint64_t now, ik_pointer_out *out);

/* Speed in counts/s (Q16) for a report magnitude, before the Scroll layer's scale. */
int64_t ik_pointer_speed_q16(const ik_pointer *pt, const ik_pointer_cfg *cfg, uint32_t magnitude);

/* Drops any motion and remainder (stick reset, layer change). */
void ik_pointer_stop(ik_pointer *pt);

#endif

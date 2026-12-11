/*
 * Pointer motion from the stick: deflection -> speed (sensitivity level, acceleration curve), the Scroll layer,
 * natural scrolling and pointing, and fractional-remainder carrying (docs/spec/controls.md). Portable, integer only.
 *
 * The stick driver hands each movement report to ik_pointer_input() as (dx, dy) in the HID sense: +x right, +y
 * towards the user (pointer down). ik_pointer_tick() then emits whole counts for the elapsed time.
 */
#ifndef IK_POINTER_H
#define IK_POINTER_H

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    uint8_t level;       /* sensitivity 1-10 */
    bool accel;          /* acceleration curve on */
    bool scroll;         /* Scroll layer active */
    bool natural_scroll; /* reverse scrolling (current profile) */
    bool natural_point;  /* reverse pointing (current profile) */
} ik_pointer_cfg;

typedef struct {
    int32_t full_scale;   /* report magnitude that means deflection 1 */
    int32_t top_speed;    /* M: counts/s at level 5, deflection >= saturation */
    int32_t scroll_num;   /* scroll speed = pointer speed * scroll_num / scroll_den */
    int32_t scroll_den;
    uint32_t hold_ms;     /* a report's velocity holds this long unless a newer one replaces it */
} ik_pointer_params;

typedef struct {
    ik_pointer_params p;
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

void ik_pointer_init(ik_pointer *pt, const ik_pointer_params *p);

/* One stick movement report at time now. */
void ik_pointer_input(ik_pointer *pt, const ik_pointer_cfg *cfg, int32_t dx, int32_t dy, uint64_t now);

/* Counts for the time since the last tick. Returns true if any field is non-zero. Counts that do not fit in a
 * report stay in the remainder for the next tick. */
bool ik_pointer_tick(ik_pointer *pt, const ik_pointer_cfg *cfg, uint64_t now, ik_pointer_out *out);

/* Speed in counts/s (Q16) for a deflection given as magnitude / full_scale, before the Scroll layer's scale. */
int64_t ik_pointer_speed_q16(const ik_pointer_params *p, const ik_pointer_cfg *cfg, uint32_t magnitude);

/* Drops any motion and remainder (stick reset, layer change). */
void ik_pointer_stop(ik_pointer *pt);

#endif

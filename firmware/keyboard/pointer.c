#include "pointer.h"

#include <string.h>

#include "curve_table.h"

/* m(L) = 2^((L - 5) / 2) in Q16, L = 1..10 (controls.md "Pointing-stick sensitivity"). */
static const uint32_t level_q16[10] = {16384, 23170, 32768, 46341, 65536, 92682, 131072, 185364, 262144, 370728};

#define ACC_ONE (65536LL * 1000LL) /* one count in the remainder's units */
#define MAX_DT_MS 50u              /* a stalled main loop does not turn into one big jump */

static uint32_t isqrt64(uint64_t v)
{
    uint64_t r = 0, bit = 1ull << 62;
    while (bit > v)
        bit >>= 2;
    while (bit) {
        if (v >= r + bit) {
            v -= r + bit;
            r = (r >> 1) + bit;
        } else {
            r >>= 1;
        }
        bit >>= 2;
    }
    return (uint32_t)r;
}

void ik_pointer_init(ik_pointer *pt, const ik_pointer_params *p)
{
    memset(pt, 0, sizeof *pt);
    pt->p = *p;
}

void ik_pointer_stop(ik_pointer *pt)
{
    pt->vx = pt->vy = 0;
    pt->moving = false;
    pt->acc[0] = pt->acc[1] = 0;
}

int64_t ik_pointer_speed_q16(const ik_pointer_params *p, const ik_pointer_cfg *cfg, uint32_t magnitude)
{
    if (p->full_scale <= 0)
        return 0;
    uint64_t rq = (uint64_t)magnitude * 65536u / (uint32_t)p->full_scale; /* deflection in Q16 */
    if (rq > 65536u)
        rq = 65536u;
    unsigned lv = cfg->level < 1 ? 1u : cfg->level > 10 ? 10u : cfg->level;
    int64_t m = level_q16[lv - 1];
    int64_t unit; /* speed / M in Q16 */
    if (cfg->accel) {
        unsigned i = (unsigned)(rq >> 8), f = (unsigned)(rq & 0xFFu);
        unit = i >= 256 ? ik_curve_q16[256]
                        : ik_curve_q16[i] + (((int64_t)ik_curve_q16[i + 1] - ik_curve_q16[i]) * f >> 8);
    } else {
        /* V_lin = 2 curve(0.5) M, so both modes agree at r = 0.5 (controls.md) */
        unit = (int64_t)rq * 2 * ik_curve_q16[128] >> 16;
    }
    return (int64_t)p->top_speed * unit * m >> 16; /* counts/s in Q16 */
}

void ik_pointer_input(ik_pointer *pt, const ik_pointer_cfg *cfg, int32_t dx, int32_t dy, uint64_t now)
{
    uint32_t mag = isqrt64((uint64_t)((int64_t)dx * dx + (int64_t)dy * dy));
    int64_t v = mag ? ik_pointer_speed_q16(&pt->p, cfg, mag) : 0;
    if (!pt->moving)
        pt->last_tick = now; /* motion starts now, not at the last idle tick */
    pt->last_input = now;
    if (v == 0) { /* inside the dead zone (or no movement): no motion, remainder cleared */
        ik_pointer_stop(pt);
        return;
    }
    pt->vx = v * dx / (int64_t)mag;
    pt->vy = v * dy / (int64_t)mag;
    pt->moving = true;
}

static int8_t take(int64_t *acc)
{
    int64_t n = *acc / ACC_ONE; /* toward zero */
    if (n > 127)
        n = 127;
    if (n < -127)
        n = -127;
    *acc -= n * ACC_ONE;
    return (int8_t)n;
}

bool ik_pointer_tick(ik_pointer *pt, const ik_pointer_cfg *cfg, uint64_t now, ik_pointer_out *out)
{
    memset(out, 0, sizeof *out);
    if (cfg->scroll != pt->was_scroll) { /* entering or leaving the Scroll layer clears the remainder */
        pt->was_scroll = cfg->scroll;
        pt->acc[0] = pt->acc[1] = 0;
    }
    uint64_t dt = now - pt->last_tick;
    pt->last_tick = now;
    if (pt->moving && now - pt->last_input > pt->p.hold_ms)
        ik_pointer_stop(pt);
    if (pt->moving) {
        if (dt > MAX_DT_MS)
            dt = MAX_DT_MS;
        int64_t vx = pt->vx, vy = pt->vy;
        if (cfg->scroll) {
            int64_t num = pt->p.scroll_num, den = pt->p.scroll_den > 0 ? pt->p.scroll_den : 1;
            /* push away = scroll up (positive wheel), push right = scroll right */
            int64_t wheel = -vy * num / den, pan = vx * num / den;
            if (cfg->natural_scroll)
                wheel = -wheel, pan = -pan;
            pt->acc[0] += wheel * (int64_t)dt;
            pt->acc[1] += pan * (int64_t)dt;
        } else {
            if (cfg->natural_point)
                vx = -vx, vy = -vy;
            pt->acc[0] += vx * (int64_t)dt;
            pt->acc[1] += vy * (int64_t)dt;
        }
    }
    int8_t a = take(&pt->acc[0]), b = take(&pt->acc[1]);
    if (cfg->scroll)
        out->wheel = a, out->pan = b;
    else
        out->x = a, out->y = b;
    return a || b;
}

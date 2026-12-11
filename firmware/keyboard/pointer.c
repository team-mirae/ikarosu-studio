#include "pointer.h"

#include <string.h>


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

/* ---- curve maths (double, only when the parameters change; no C library) ---- */

static double ln_d(double x) /* x > 0 */
{
    int e = 0;
    while (x >= 2.0)
        x *= 0.5, e++;
    while (x < 1.0)
        x *= 2.0, e--;
    double z = (x - 1.0) / (x + 1.0), z2 = z * z, term = z, sum = 0.0; /* ln x = 2 atanh z, |z| <= 1/3 */
    for (int k = 1; k < 26; k += 2) { /* |z| <= 1/3: 13 terms, error < 1e-13 */
        sum += term / k;
        term *= z2;
    }
    return 2.0 * sum + e * 0.69314718055994530942;
}

static double exp_d(double y)
{
    int k = (int)(y / 0.69314718055994530942);
    double r = y - k * 0.69314718055994530942, term = 1.0, sum = 1.0;
    for (int n = 1; n < 17; n++) { /* |r| < ln 2: error < 1e-15 */
        term *= r / n;
        sum += term;
    }
    while (k > 0)
        sum *= 2.0, k--;
    while (k < 0)
        sum *= 0.5, k++;
    return sum;
}

static double pow_d(double x, double y) { return x <= 0.0 ? 0.0 : exp_d(y * ln_d(x)); }

double ik_pointer_curve(const ik_pointer_params *p, double r)
{
    double t = p->dz / 1000.0, fine = p->fine / 1000.0, a = p->fine_exp / 1000.0;
    double knee = p->knee / 1000.0, w = p->width / 1000.0;
    if (r <= t)
        return 0.0;
    if (r > 1.0)
        r = 1.0;
    double x = (r - t) / (1.0 - t);
    double k = (r - (knee - w / 2.0)) / w;
    k = k < 0.0 ? 0.0 : k > 1.0 ? 1.0 : k;
    double S = k * k * (3.0 - 2.0 * k);
    double c = S >= 1.0 || fine <= 0.0 ? S : fine * pow_d(x, a) * (1.0 - S) + S;
    return c < 0.0 ? 0.0 : c > 1.0 ? 1.0 : c;
}

int ik_pointer_params_check(const ik_pointer_params *p)
{
    bool ok = p->full_scale >= 10 && p->full_scale <= 255 && p->top_speed >= 50 && p->top_speed <= 20000 &&
              p->dz <= 300 && p->fine <= 1000 && p->fine_exp >= 300 && p->fine_exp <= 6000 && p->width >= 20 &&
              p->width <= 1000 && p->knee <= 1000 && p->knee >= p->dz && p->scroll >= 1 && p->scroll <= 1000 &&
              p->hold_ms >= 5 && p->hold_ms <= 200;
    return ok ? 0 : -1;
}

static void build(ik_pointer *pt)
{
    for (unsigned i = 0; i <= 256; i++)
        pt->curve[i] = (uint32_t)(ik_pointer_curve(&pt->p, i / 256.0) * 65536.0 + 0.5);
}

void ik_pointer_init(ik_pointer *pt, const ik_pointer_params *p)
{
    memset(pt, 0, sizeof *pt);
    pt->p = *p;
    build(pt);
}

int ik_pointer_set_params(ik_pointer *pt, const ik_pointer_params *p)
{
    if (ik_pointer_params_check(p))
        return -1;
    pt->p = *p;
    build(pt);
    ik_pointer_stop(pt);
    return 0;
}

void ik_pointer_stop(ik_pointer *pt)
{
    pt->vx = pt->vy = 0;
    pt->moving = false;
    pt->acc[0] = pt->acc[1] = 0;
}

int64_t ik_pointer_speed_q16(const ik_pointer *pt, const ik_pointer_cfg *cfg, uint32_t magnitude)
{
    const ik_pointer_params *p = &pt->p;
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
        unit = i >= 256 ? pt->curve[256]
                        : pt->curve[i] + (((int64_t)pt->curve[i + 1] - pt->curve[i]) * f >> 8);
    } else {
        /* V_lin = 2 curve(0.5) M, so both modes agree at r = 0.5 (controls.md) */
        unit = (int64_t)rq * 2 * pt->curve[128] >> 16;
    }
    return (int64_t)p->top_speed * unit * m >> 16; /* counts/s in Q16 */
}

void ik_pointer_input(ik_pointer *pt, const ik_pointer_cfg *cfg, int32_t dx, int32_t dy, uint64_t now)
{
    uint32_t mag = isqrt64((uint64_t)((int64_t)dx * dx + (int64_t)dy * dy));
    int64_t v = mag ? ik_pointer_speed_q16(pt, cfg, mag) : 0;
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
            int64_t num = pt->p.scroll, den = 1000;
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

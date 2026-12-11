/* docs/spec/controls.md test vectors 4-6 and the Scroll layer / natural options, for firmware/keyboard/pointer.c. */
#include "../firmware/keyboard/pointer.h"
#include "../firmware/keyboard/curve_table.h"
#include "check.h"

#include <math.h>

static double formula(double r) /* controls.md, M = 1 */
{
    const double t = 0.06, s = 0.75, a = 2.2, b = 5, F = 0.25;
    if (r <= t)
        return 0;
    double fine = F * pow((r - t) / (1 - t), a), fs = F * pow((s - t) / (1 - t), a);
    double k = (r - t) / (s - t) < 1 ? (r - t) / (s - t) : 1;
    double v = fine + (1 - fs > 0 ? 1 - fs : 0) * pow(k, b);
    return v < 1 ? v : 1;
}

static const ik_pointer_params P = {1000, 8000, 2, 5, 30};

static double speed(unsigned level, bool accel, double r)
{
    ik_pointer_cfg c = {level, accel, false, false, false};
    return (double)ik_pointer_speed_q16(&P, &c, (uint32_t)lround(r * P.full_scale)) / 65536.0;
}

static int near(double a, double b, double tol) { return fabs(a - b) <= tol; }

/* Runs `ms` milliseconds of constant input (one report every 10 ms) and sums what comes out. */
static void run(ik_pointer *pt, const ik_pointer_cfg *c, int dx, int dy, unsigned ms, long sum[4])
{
    static uint64_t now = 1000;
    sum[0] = sum[1] = sum[2] = sum[3] = 0;
    ik_pointer_out o;
    ik_pointer_tick(pt, c, now, &o);
    for (unsigned t = 0; t < ms; t++) {
        if (t % 10 == 0)
            ik_pointer_input(pt, c, dx, dy, now);
        now++;
        ik_pointer_tick(pt, c, now, &o);
        sum[0] += o.x, sum[1] += o.y, sum[2] += o.wheel, sum[3] += o.pan;
    }
    now += 1000; /* let the motion end */
    ik_pointer_tick(pt, c, now, &o);
    ik_pointer_stop(pt);
}

int main(void)
{
    /* the table is the formula */
    for (unsigned i = 0; i <= 256; i++)
        CHECK(near(ik_curve_q16[i] / 65536.0, formula(i / 256.0), 1.0 / 65536));
    /* vector 4: acceleration on, level 5, M = 8000 */
    CHECK(speed(5, true, 0.06) == 0);
    CHECK(near(speed(5, true, 0.1), 1.93, 0.3));
    CHECK(near(speed(5, true, 0.3), 134.8, 1.5));
    CHECK(near(speed(5, true, 0.5), 1113.2, 2));
    CHECK(near(speed(5, true, 0.75), 8000, 1) && near(speed(5, true, 1.0), 8000, 1));
    CHECK(near(speed(5, true, 2.0), 8000, 1)); /* capped at deflection 1 */
    CHECK(near(speed(7, true, 0.5), 2 * 1113.2, 4) && near(speed(1, true, 0.5), 1113.2 / 4, 1));
    /* vector 5: acceleration off, same speed at r = 0.5 at every level; linear */
    for (unsigned l = 1; l <= 10; l++)
        CHECK(near(speed(l, false, 0.5), speed(l, true, 0.5), 1));
    CHECK(near(speed(5, false, 1.0), 2226.4, 3) && near(speed(5, false, 0.25), 556.6, 2));

    ik_pointer pt;
    long s[4];
    ik_pointer_init(&pt, &P);
    /* vector 6: 300 counts/s for 1 s -> exactly 300 counts (acceleration off: r = 300 / 2226.42) */
    ik_pointer_cfg lin = {5, false, false, false, false};
    int64_t v = ik_pointer_speed_q16(&P, &lin, 135);
    run(&pt, &lin, 135, 0, 1000, s);
    CHECK(s[0] == (long)(v / 65536) && s[1] == 0);
    /* direction: +dx right, +dy down; natural pointing reverses both */
    ik_pointer_cfg c = {5, true, false, false, false};
    run(&pt, &c, 300, 400, 500, s); /* r = 0.5 */
    CHECK(s[0] > 0 && s[1] > 0 && near((double)s[1] / s[0], 4.0 / 3, 0.02) && s[2] == 0 && s[3] == 0);
    CHECK(near(s[0] * s[0] + s[1] * s[1], 556.6 * 556.6, 556.6 * 6));
    c.natural_point = true;
    long n[4];
    run(&pt, &c, 300, 400, 500, n);
    CHECK(n[0] == -s[0] && n[1] == -s[1]);
    /* Scroll layer: push away (dy < 0) = wheel up, push right = pan right; scale 0.4; no pointer motion */
    c.natural_point = false, c.scroll = true;
    run(&pt, &c, 0, -500, 1000, s);
    CHECK(s[0] == 0 && s[1] == 0 && s[2] > 0 && s[3] == 0 && near(s[2], 1113.2 * 0.4, 2));
    run(&pt, &c, 500, 0, 1000, s);
    CHECK(s[3] > 0 && s[2] == 0);
    c.natural_scroll = true;
    run(&pt, &c, 0, -500, 1000, n);
    CHECK(n[2] < 0 && near(n[2], -1113.2 * 0.4, 2));
    /* dead zone with acceleration on: nothing */
    c.scroll = false;
    run(&pt, &c, 50, 0, 1000, s);
    CHECK(s[0] == 0 && s[1] == 0);
    /* motion ends hold_ms after the last report */
    ik_pointer_out o;
    ik_pointer_cfg d = {5, true, false, false, false};
    ik_pointer_input(&pt, &d, 1000, 0, 5000);
    CHECK(ik_pointer_tick(&pt, &d, 5010, &o) && o.x > 0);
    ik_pointer_tick(&pt, &d, 5040, &o);
    CHECK(!ik_pointer_tick(&pt, &d, 5050, &o));
    /* a big backlog leaves the rest for later ticks, at most 127 a report */
    ik_pointer_input(&pt, &d, 1000, 0, 6000);
    CHECK(ik_pointer_tick(&pt, &d, 6030, &o) && o.x == 127);
    TEST_DONE("test_pointer");
}

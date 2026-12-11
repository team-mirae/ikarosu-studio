/* firmware/keyboard/pointer.c: the tunable curve (DECISIONS.md D-CURVE) against libm, levels, linear mode, the
 * Scroll layer, natural options, remainder carrying (controls.md vector 6), hold and backlog. */
#include "../firmware/keyboard/pointer.h"
#include "check.h"

#include <math.h>

static double formula(const ik_pointer_params *p, double r) /* the curve of pointer.h, with libm */
{
    double t = p->dz / 1000.0, F = p->fine / 1000.0, a = p->fine_exp / 1000.0, kn = p->knee / 1000.0,
           w = p->width / 1000.0;
    if (r <= t)
        return 0;
    if (r > 1)
        r = 1;
    double x = (r - t) / (1 - t), k = (r - (kn - w / 2)) / w;
    k = k < 0 ? 0 : k > 1 ? 1 : k;
    double S = k * k * (3 - 2 * k);
    return F * pow(x, a) * (1 - S) + S;
}

static const ik_pointer_params D = IK_POINTER_DEFAULTS;
static ik_pointer PT;

static double speed(unsigned level, bool accel, double m)
{
    ik_pointer_cfg c = {level, accel, false, false, false};
    return (double)ik_pointer_speed_q16(&PT, &c, (uint32_t)lround(m)) / 65536.0;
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
    /* the firmware's own pow/exp/ln match libm, for the defaults and other shapes */
    const ik_pointer_params shapes[] = {D,
                                        {80, 1200, 0, 250, 2200, 600, 500, 20, 15},
                                        {60, 900, 100, 0, 3000, 300, 100, 50, 20},
                                        {100, 3000, 20, 500, 800, 800, 400, 10, 10}};
    for (unsigned s = 0; s < 4; s++) {
        CHECK(ik_pointer_params_check(&shapes[s]) == 0);
        double prev = 0;
        for (unsigned i = 0; i <= 1000; i++) {
            double r = i / 1000.0, c = ik_pointer_curve(&shapes[s], r);
            CHECK(near(c, formula(&shapes[s], r), 1e-9));
            CHECK(c >= prev - 1e-12 && c <= 1.0); /* monotonic, never above top speed */
            prev = c;
        }
    }
    ik_pointer_init(&PT, &D);
    for (unsigned i = 0; i <= 256; i++)
        CHECK(near(PT.curve[i] / 65536.0, formula(&D, i / 256.0), 1.0 / 65536));

    /* the shape asked for: very slow, a rapid rise, a plateau (defaults: full scale 80, M 1,200) */
    CHECK(speed(5, true, 3) == 0);                        /* dead zone: m <= 3.2 */
    CHECK(speed(5, true, 16) < 15);                       /* light push: very slow */
    CHECK(speed(5, true, 24) < 30);                       /* still slow where the rise begins (r = 0.30) */
    CHECK(near(speed(5, true, 36), 1200 * formula(&D, 0.45), 2)); /* middle of the rise */
    CHECK(speed(5, true, 36) > 550 && speed(5, true, 36) < 700);
    CHECK(near(speed(5, true, 48), 1200, 1));             /* plateau from r = 0.60 */
    CHECK(near(speed(5, true, 84), 1200, 1));             /* the hardest push measured */
    CHECK(near(speed(7, true, 48), 2400, 2) && near(speed(1, true, 48), 300, 1));
    /* acceleration off: linear, equal to the curve at r = 0.5 */
    for (unsigned l = 1; l <= 10; l++)
        CHECK(near(speed(l, false, 40), speed(l, true, 40), 1));
    CHECK(near(speed(5, false, 20), speed(5, false, 40) / 2, 1));

    /* live tuning: invalid values change nothing; valid ones rebuild the table */
    ik_pointer_params bad = D;
    bad.width = 0;
    CHECK(ik_pointer_set_params(&PT, &bad) == -1 && PT.p.width == D.width);
    ik_pointer_params faster = D;
    faster.top_speed = 2400;
    CHECK(ik_pointer_set_params(&PT, &faster) == 0 && near(speed(5, true, 60), 2400, 1));
    CHECK(ik_pointer_set_params(&PT, &D) == 0);

    long s[4], n[4];
    /* controls.md vector 6: a constant speed for 1 s emits exactly its whole counts */
    ik_pointer_cfg lin = {5, false, false, false, false};
    int64_t v = ik_pointer_speed_q16(&PT, &lin, 10);
    run(&PT, &lin, 10, 0, 1000, s);
    CHECK(s[0] == (long)(v / 65536) && s[1] == 0);
    /* direction: +dx right, +dy down; natural pointing reverses both */
    ik_pointer_cfg c = {5, true, false, false, false};
    run(&PT, &c, 18, 24, 500, s); /* m = 30 */
    CHECK(s[0] > 0 && s[1] > 0 && near((double)s[1] / s[0], 4.0 / 3, 0.05) && s[2] == 0 && s[3] == 0);
    c.natural_point = true;
    run(&PT, &c, 18, 24, 500, n);
    CHECK(n[0] == -s[0] && n[1] == -s[1]);
    /* Scroll layer: push away (dy < 0) = wheel up, push right = pan right; scale 20 per mille; no pointer motion */
    c.natural_point = false, c.scroll = true;
    run(&PT, &c, 0, -60, 1000, s);
    CHECK(s[0] == 0 && s[1] == 0 && s[3] == 0 && near(s[2], 1200 * 0.02, 1));
    run(&PT, &c, 60, 0, 1000, s);
    CHECK(s[3] > 0 && s[2] == 0);
    c.natural_scroll = true;
    run(&PT, &c, 0, -60, 1000, n);
    CHECK(near(n[2], -1200 * 0.02, 1));
    /* dead zone: nothing */
    c.scroll = false;
    run(&PT, &c, 3, 0, 1000, s);
    CHECK(s[0] == 0 && s[1] == 0);
    /* motion ends hold_ms after the last report */
    ik_pointer_out o;
    ik_pointer_cfg d = {5, true, false, false, false};
    ik_pointer_input(&PT, &d, 80, 0, 5000);
    CHECK(ik_pointer_tick(&PT, &d, 5010, &o) && o.x > 0);
    ik_pointer_tick(&PT, &d, 5015, &o);
    CHECK(!ik_pointer_tick(&PT, &d, 5030, &o));
    /* a big backlog leaves the rest for later ticks, at most 127 a report */
    ik_pointer_params big = D;
    big.top_speed = 20000;
    CHECK(ik_pointer_set_params(&PT, &big) == 0);
    ik_pointer_input(&PT, &d, 80, 0, 6000);
    CHECK(ik_pointer_tick(&PT, &d, 6010, &o) && o.x == 127);
    TEST_DONE("test_pointer");
}

/*
 * stickemu: drive the firmware's pointer code (firmware/keyboard/pointer.c) with a simulated hand on a simulated
 * stick, and see where the cursor goes. For tuning and critique on the host; not a test.
 *
 *   stickemu [--NAME=value ...] [--seed=N] [--tremor=pct] [--noise=counts] [--level=1..10] [--trace] script
 *
 * NAME is one of the AT+STICKTUNE names (FS M DZ FINE EXP KNEE WIDTH SM HOLD SDZ SFINE SEXP SKNEE SWIDTH); the
 * defaults are the firmware's built-in values. The script (one command per line, '#' comments) is what the hand does:
 *
 *   push <deg> <m> <ms>          hold force m (counts per report) in direction deg (0 = right, 90 = up/away)
 *   ramp <deg> <m0> <m1> <ms>    force changes linearly from m0 to m1
 *   release <ms>                 no force
 *   scroll on|off                Scroll layer (middle thumb) held or not
 *   mark <label>                 print the cursor position here
 *
 * Model (simplified, stated so results can be judged):
 *   - the stick reports every 10 ms (measured on the JIS unit) while force is applied; nothing at rest
 *   - reported (dx, dy) = force vector * (1 + tremor), tremor = 9 Hz sinusoid of `--tremor` percent amplitude plus
 *     white noise, plus sensor noise of `--noise` counts (sd) per axis, rounded to integers
 *   - the firmware drops packets with |dx| or |dy| > 80 (stick.md validity filter)
 *   - the host maps 1 count = 1 point, no OS acceleration (macOS adds its own on top in reality)
 *   - screen 1710 x 1112 points (the user's MacBook Air), cursor clamped to it, starts at the centre
 * Output: per segment the cursor travel, final position, speeds, and stutter (10 ms windows with no motion while
 * force was above the dead zone); with --trace every 10 ms.
 */
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../firmware/keyboard/pointer.h"

#define W 1710.0
#define H 1112.0

static unsigned long long rng = 88172645463325252ull;
static double urand(void)
{
    rng ^= rng << 13, rng ^= rng >> 7, rng ^= rng << 17;
    return (rng >> 11) * (1.0 / 9007199254740992.0);
}
static double gauss(void)
{
    double u = urand() + 1e-12, v = urand();
    return sqrt(-2 * log(u)) * cos(2 * M_PI * v);
}

static ik_pointer pt;
static ik_pointer_cfg cfg = {5, true, false, false, false};
static double cx = W / 2, cy = H / 2, scroll_v, scroll_h;
static unsigned long long now = 1000;
static double tremor = 5, noise = 0.7;
static int trace;
static unsigned dropped_total;

typedef struct {
    double travel, vmax, vsum;
    unsigned windows, moving_windows, stutter, dropped;
    double x0, y0;
} seg_stats;

/* One 10 ms window with force (fx, fy) in counts (+x right, +y away). */
static void window(double fx, double fy, seg_stats *st)
{
    double f = sqrt(fx * fx + fy * fy);
    double t = now / 1000.0;
    double k = 1 + tremor / 100.0 * (sin(2 * M_PI * 9 * t) * 0.7 + gauss() * 0.5);
    int dx = 0, dy = 0;
    bool sent = false;
    if (f > 0.01) {
        /* the stick's own frame: right push = negative dx, away = negative dy (stick.md); pointer x = -dx, y = dy */
        dx = (int)lround(-fx * k + gauss() * noise);
        dy = (int)lround(-fy * k + gauss() * noise);
        if (abs(dx) > 80 || abs(dy) > 80) {
            st->dropped++, dropped_total++;
        } else {
            ik_pointer_input(&pt, &cfg, -dx, dy, now);
            sent = true;
        }
    }
    double moved = 0;
    for (int ms = 0; ms < 10; ms++) {
        now++;
        ik_pointer_out o;
        ik_pointer_tick(&pt, &cfg, now, &o);
        double ox = cx, oy = cy;
        cx += o.x, cy += o.y;
        cx = cx < 0 ? 0 : cx > W - 1 ? W - 1 : cx;
        cy = cy < 0 ? 0 : cy > H - 1 ? H - 1 : cy;
        moved += hypot(cx - ox, cy - oy);
        scroll_v += o.wheel, scroll_h += o.pan;
    }
    st->windows++;
    st->travel += moved;
    double v = moved * 100; /* points per second over this window */
    if (v > st->vmax)
        st->vmax = v;
    if (moved > 0)
        st->moving_windows++, st->vsum += v;
    double r = f / pt.p.full_scale;
    if (r > pt.p.dz / 1000.0 + 0.01 && moved == 0)
        st->stutter++;
    if (trace)
        printf("  t=%llu force=%.1f sent=%s(%d,%d) cursor=(%.0f,%.0f) v=%.0f pt/s wheel=%.0f pan=%.0f\n", now,
               f, sent ? "" : "DROP", dx, dy, cx, cy, v, scroll_v, scroll_h);
}

static void report(const char *what, seg_stats *st)
{
    printf("%-28s travel=%7.1f pt  end=(%6.1f,%6.1f)  d=(%+7.1f,%+7.1f)  vmax=%6.0f  vmean=%6.0f pt/s  "
           "stutter=%u/%u  dropped=%u  wheel=%.0f pan=%.0f\n",
           what, st->travel, cx, cy, cx - st->x0, -(cy - st->y0), st->vmax,
           st->moving_windows ? st->vsum / st->moving_windows : 0, st->stutter, st->windows, st->dropped, scroll_v,
           scroll_h);
}

int main(int argc, char **argv)
{
    ik_pointer_params p = IK_POINTER_DEFAULTS;
    const char *script = NULL;
    static const char *const names[] = {"FS", "M",    "DZ",  "FINE",  "EXP",  "KNEE",  "WIDTH",
                                        "SM", "HOLD", "SDZ", "SFINE", "SEXP", "SKNEE", "SWIDTH"};
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i];
        if (strncmp(a, "--", 2) != 0) {
            script = a;
            continue;
        }
        a += 2;
        const char *eq = strchr(a, '=');
        long v = eq ? strtol(eq + 1, NULL, 10) : 0;
        size_t n = eq ? (size_t)(eq - a) : strlen(a);
        int done = 0;
        for (unsigned k = 0; k < 14; k++)
            if (strlen(names[k]) == n && strncasecmp(a, names[k], n) == 0) {
                long *dst = NULL;
                (void)dst;
                switch (k) {
                case 0: p.full_scale = (int32_t)v; break;
                case 1: p.top_speed = (int32_t)v; break;
                case 2: p.dz = (uint16_t)v; break;
                case 3: p.fine = (uint16_t)v; break;
                case 4: p.fine_exp = (uint16_t)v; break;
                case 5: p.knee = (uint16_t)v; break;
                case 6: p.width = (uint16_t)v; break;
                case 7: p.s_top = (uint16_t)v; break;
                case 8: p.hold_ms = (uint16_t)v; break;
                case 9: p.s_dz = (uint16_t)v; break;
                case 10: p.s_fine = (uint16_t)v; break;
                case 11: p.s_exp = (uint16_t)v; break;
                case 12: p.s_knee = (uint16_t)v; break;
                case 13: p.s_width = (uint16_t)v; break;
                }
                done = 1;
            }
        if (done)
            continue;
        if (!strncmp(a, "seed", n))
            rng = 88172645463325252ull ^ (unsigned long long)v * 0x9E3779B97F4A7C15ull;
        else if (!strncmp(a, "tremor", n))
            tremor = strtod(eq + 1, NULL);
        else if (!strncmp(a, "noise", n))
            noise = strtod(eq + 1, NULL);
        else if (!strncmp(a, "level", n))
            cfg.level = (uint8_t)v;
        else if (!strncmp(a, "trace", n))
            trace = 1;
        else {
            fprintf(stderr, "unknown option --%s\n", a);
            return 2;
        }
    }
    if (!script) {
        fprintf(stderr, "usage: stickemu [--FS=.. --M=.. ... --seed=N --tremor=pct --noise=counts --level=L --trace] "
                        "script\n");
        return 2;
    }
    if (ik_pointer_params_check(&p)) {
        fprintf(stderr, "parameters out of range (see AT+STICKTUNE)\n");
        return 2;
    }
    ik_pointer_init(&pt, &p);
    printf("params FS=%d M=%d DZ=%u FINE=%u EXP=%u KNEE=%u WIDTH=%u SM=%u HOLD=%u SDZ=%u SFINE=%u SEXP=%u SKNEE=%u "
           "SWIDTH=%u level=%u tremor=%.1f%% noise=%.2f\n",
           p.full_scale, p.top_speed, p.dz, p.fine, p.fine_exp, p.knee, p.width, p.s_top, p.hold_ms, p.s_dz, p.s_fine,
           p.s_exp, p.s_knee, p.s_width, cfg.level, tremor, noise);
    FILE *f = fopen(script, "r");
    if (!f) {
        perror(script);
        return 2;
    }
    char line[256];
    unsigned lineno = 0;
    while (fgets(line, sizeof line, f)) {
        lineno++;
        char *h = strchr(line, '#');
        if (h)
            *h = 0;
        char cmd[32] = "";
        double a1 = 0, a2 = 0, a3 = 0, a4 = 0;
        int n = sscanf(line, "%31s %lf %lf %lf %lf", cmd, &a1, &a2, &a3, &a4);
        if (n <= 0)
            continue;
        seg_stats st = {0};
        st.x0 = cx, st.y0 = cy;
        char label[96];
        snprintf(label, sizeof label, "%u: %s", lineno, cmd);
        if (!strcmp(cmd, "push") && n == 4) {
            snprintf(label, sizeof label, "%u: push %g %g %g", lineno, a1, a2, a3);
            for (int t = 0; t < (int)(a3 / 10); t++)
                window(a2 * cos(a1 * M_PI / 180), a2 * sin(a1 * M_PI / 180), &st);
        } else if (!strcmp(cmd, "ramp") && n == 5) {
            snprintf(label, sizeof label, "%u: ramp %g %g->%g %g", lineno, a1, a2, a3, a4);
            int steps = (int)(a4 / 10);
            for (int t = 0; t < steps; t++) {
                double m = a2 + (a3 - a2) * (steps > 1 ? (double)t / (steps - 1) : 1);
                window(m * cos(a1 * M_PI / 180), m * sin(a1 * M_PI / 180), &st);
            }
        } else if (!strcmp(cmd, "release") && n == 2) {
            snprintf(label, sizeof label, "%u: release %g", lineno, a1);
            for (int t = 0; t < (int)(a1 / 10); t++)
                window(0, 0, &st);
        } else if (!strcmp(cmd, "scroll")) {
            char arg[8] = "";
            sscanf(line, "%*s %7s", arg);
            cfg.scroll = !strcmp(arg, "on");
            printf("%u: scroll %s\n", lineno, cfg.scroll ? "on" : "off");
            continue;
        } else if (!strcmp(cmd, "mark")) {
            char lab[64] = "";
            sscanf(line, "%*s %63s", lab);
            printf("%u: mark %s cursor=(%.1f,%.1f)\n", lineno, lab, cx, cy);
            continue;
        } else {
            fprintf(stderr, "line %u: cannot read '%s'\n", lineno, cmd);
            return 2;
        }
        report(label, &st);
    }
    printf("final cursor=(%.1f,%.1f) dropped=%u wheel=%.0f pan=%.0f\n", cx, cy, dropped_total, scroll_v, scroll_h);
    return 0;
}

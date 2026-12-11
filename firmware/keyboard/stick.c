#include "stick.h"

#include <string.h>

void (*ik_stick_raw_hook)(int32_t dx, int32_t dy);
void (*ik_stick_tap_hook)(bool down);

static void set_tap(ik_stick *s, bool down)
{
    if (down == s->tap)
        return;
    s->tap = down;
    if (down)
        s->taps++;
    if (ik_stick_tap_hook)
        ik_stick_tap_hook(down);
}

#define STORM_ERRORS 2000u /* frame errors in one second: treat the stick as failed */

static void enter(ik_stick *s, ik_stick_state st, uint64_t now)
{
    s->state = st;
    s->t0 = now;
    s->step = 0;
}

static int16_t drained_last = -1;
static void drain(void)
{
    uint8_t b;
    uint64_t t;
    while (stick_hw_get(&b, &t))
        drained_last = b;
}

/* Diagnostics: the bytes the stick sends after FF and F4 (AT+STICKINFO). */
static void seen(ik_stick *s, uint8_t b)
{
    s->last_byte = b;
    if (s->seen_n < sizeof s->seen)
        s->seen[s->seen_n++] = b;
}

static void power_on(ik_stick *s, uint64_t now)
{
    s->seen_n = 0;
    stick_hw_rx(true); /* edge interrupt armed, then power (stick.md "Ours", step 2) */
    stick_hw_power(true);
    s->err_base = stick_hw_frame_errors();
    s->err_t = now;
    enter(s, STICK_POWERING, now);
}

static void power_off(void)
{
    stick_hw_rx(false);
    stick_hw_power(false);
}

static void fail_attempt_why(ik_stick *s, uint64_t now, unsigned why, int byte);
#define fail_attempt(s, now) fail_attempt_why((s), (now), STICK_FAIL_NONE, -1)

static void fail_attempt_why(ik_stick *s, uint64_t now, unsigned why, int byte)
{
    set_tap(s, false);
    if (why != STICK_FAIL_NONE) {
        s->fail = (uint8_t)why;
        s->fail_byte = (int16_t)byte;
    }
    power_off();
    s->total_attempts++;
    if (++s->attempts < STICK_ATTEMPTS)
        enter(s, STICK_COOLDOWN, now);
    else
        enter(s, STICK_ABSENT, now);
}

/* Sends a command and moves to `next`, where the reply is awaited. */
static void command(ik_stick *s, uint8_t b, ik_stick_state next, uint64_t now)
{
    drain();
    s->cmd = b;
    s->resends = 0;
    if (stick_hw_send(b) != 0) {
        fail_attempt_why(s, now, STICK_FAIL_SEND, -1);
        return;
    }
    enter(s, next, now);
}

/* FE to a command: the same byte again, up to 2 more times. True if resent. */
static bool resend(ik_stick *s, uint64_t now)
{
    if (s->resends >= 2)
        return false;
    s->resends++;
    if (stick_hw_send(s->cmd) != 0)
        return false;
    s->t0 = now;
    return true;
}

void ik_stick_init(ik_stick *s)
{
    memset(s, 0, sizeof *s);
    s->id = -1;
    s->fail_byte = s->last_byte = -1;
}

void ik_stick_start(ik_stick *s, uint64_t now)
{
    s->attempts = 0;
    power_on(s, now);
}

void ik_stick_reinit(ik_stick *s, uint64_t now)
{
    set_tap(s, false);
    power_off();
    s->attempts = 0;
    enter(s, STICK_COOLDOWN, now);
}

bool ik_stick_decode(const uint8_t p[3], int32_t *dx, int32_t *dy)
{
    if (!(p[0] & 0x08u) || (p[0] & 0xC0u))
        return false; /* not a packet start, or an overflow bit */
    int32_t x = (int32_t)p[1] - ((p[0] & 0x10u) ? 256 : 0);
    int32_t y = (int32_t)p[2] - ((p[0] & 0x20u) ? 256 : 0);
    if (x > STICK_LIMIT || x < -STICK_LIMIT || y > STICK_LIMIT || y < -STICK_LIMIT)
        return false;
    *dx = x, *dy = y;
    return true;
}

static uint32_t isqrt(uint32_t v)
{
    uint32_t r = 0;
    while ((r + 1) * (r + 1) <= v)
        r++;
    return r; /* v <= 2 * 80^2: at most 113 steps */
}

static void accept(ik_stick *s, int32_t dx, int32_t dy, uint64_t t, ik_stick_motion_fn motion)
{
    s->packets++;
    uint32_t m = isqrt((uint32_t)(dx * dx + dy * dy));
    if (m > s->max_m)
        s->max_m = m;
    if (s->last_pkt_t && t - s->last_pkt_t < 100) {
        s->intervals[s->iv_i] = (uint16_t)(t - s->last_pkt_t);
        s->iv_i = (uint8_t)((s->iv_i + 1u) % 16u);
        if (s->iv_n < 16)
            s->iv_n++;
    }
    s->last_pkt_t = t;
    if (ik_stick_raw_hook)
        ik_stick_raw_hook(dx, dy);
    if (motion)
        motion(-dx, dy, t); /* stick.md "Axis orientation": the module is turned 180 degrees */
}

/* Packet assembly in READY. Returns false if the byte started a self-reset recovery. */
static bool packet_byte(ik_stick *s, uint8_t b, uint64_t t, uint64_t now, ik_stick_motion_fn motion)
{
    if (s->pkt_n && t - s->pkt_t > STICK_PACKET_GAP_MS) {
        s->dropped++;
        s->pkt_n = 0;
    }
    s->pkt_t = t;
    if (s->pkt_n == 0) {
        if (b & 0x08u)
            s->pkt[s->pkt_n++] = b; /* else: cannot start a packet, discarded */
        return true;
    }
    if (s->pkt_n == 1 && s->pkt[0] == 0xAA && b == 0x00) { /* the stick reset itself */
        s->pkt_n = 0;
        command(s, 0xF4, STICK_REENABLE, now);
        return false;
    }
    s->pkt[s->pkt_n++] = b;
    if (s->pkt_n < 3)
        return true;
    s->pkt_n = 0;
    set_tap(s, s->pkt[0] & 0x01u); /* valid in every packet, motion or not */
    int32_t dx, dy;
    if (ik_stick_decode(s->pkt, &dx, &dy))
        accept(s, dx, dy, t, motion);
    else
        s->dropped++;
    return true;
}

static void storm_check(ik_stick *s, uint64_t now)
{
    if (now - s->err_t < 1000)
        return;
    uint32_t e = stick_hw_frame_errors();
    bool storm = e - s->err_base > STORM_ERRORS;
    s->err_base = e;
    s->err_t = now;
    if (storm) { /* a floating or noisy clock line: off, as absent */
        set_tap(s, false);
        s->fail = STICK_FAIL_STORM;
        power_off();
        s->attempts = STICK_ATTEMPTS;
        enter(s, STICK_ABSENT, now);
    }
}

void ik_stick_step(ik_stick *s, uint64_t now, ik_stick_motion_fn motion)
{
    uint8_t b;
    uint64_t t;
    switch (s->state) {
    case STICK_OFF:
        return;
    case STICK_COOLDOWN:
        if (now - s->t0 >= STICK_COOLDOWN_MS)
            power_on(s, now);
        return;
    case STICK_ABSENT:
        if (now - s->t0 >= STICK_RETRY_MS) {
            s->attempts = STICK_ATTEMPTS - 1u; /* one attempt, then absent again */
            power_on(s, now);
        }
        return;
    default:
        break;
    }
    storm_check(s, now);
    if (s->state == STICK_ABSENT)
        return;
    if (stick_hw_overflowed())
        s->pkt_n = 0;

    switch (s->state) {
    case STICK_POWERING:
        drain(); /* power-on self-test output is discarded */
        if (drained_last >= 0)
            s->last_byte = drained_last;
        if (now - s->t0 >= STICK_POWER_WAIT_MS)
            command(s, 0xFF, STICK_RESET, now);
        return;
    case STICK_RESET:
        /* Lenient, as stock (stick.md "What stock sends": stock never checks these replies): collect what the
         * stick sends for up to 1 s, stop early once AA and the ID byte are in, never fail on a missing reply. A
         * failed send (no clock, no line-level ack) is still a failed attempt. DECISIONS.md D-STICK-LENIENT. */
        while (s->state == STICK_RESET && stick_hw_get(&b, &t)) {
            seen(s, b);
            if (b == 0xFE && s->step == 0 && resend(s, now))
                continue;
            if (b == 0xFA && s->step == 0)
                s->step = 1;
            else if (b == 0xAA && s->step <= 1)
                s->step = 2;
            else if (s->step == 2) {
                s->id = b;
                command(s, 0xF4, STICK_ENABLE, now);
            }
        }
        if (s->state == STICK_RESET && now - s->t0 > STICK_SELFTEST_MS) {
            if (s->step < 2)
                s->fail = s->step == 0 ? STICK_FAIL_NO_FA : STICK_FAIL_NO_AA; /* noted, not fatal */
            command(s, 0xF4, STICK_ENABLE, now);
        }
        return;
    case STICK_ENABLE:
    case STICK_REENABLE:
        while (stick_hw_get(&b, &t)) {
            seen(s, b);
            if (b == 0xFE && resend(s, now))
                continue;
            if (b == 0xFA) {
                enter(s, s->state == STICK_ENABLE ? STICK_SETTLE : STICK_READY, now);
                s->pkt_n = 0;
                return;
            }
        }
        if (now - s->t0 > STICK_ENABLE_WAIT_MS) { /* no FA: carry on as stock does; packets will tell */
            s->fail = STICK_FAIL_ENABLE;
            enter(s, s->state == STICK_ENABLE ? STICK_SETTLE : STICK_READY, now);
            s->pkt_n = 0;
        }
        return;
    case STICK_SETTLE:
        drain();
        if (now - s->t0 >= STICK_SETTLE_MS) {
            enter(s, STICK_READY, now);
            s->pkt_n = 0;
            s->attempts = 0;
        }
        return;
    case STICK_READY:
        while (stick_hw_get(&b, &t))
            if (!packet_byte(s, b, t, now, motion))
                return;
        return;
    default:
        return;
    }
}

unsigned ik_stick_interval_ms(const ik_stick *s)
{
    if (!s->iv_n)
        return 0;
    uint16_t v[16];
    memcpy(v, s->intervals, sizeof v);
    for (unsigned i = 1; i < s->iv_n; i++) /* insertion sort of at most 16 */
        for (unsigned j = i; j > 0 && v[j - 1] > v[j]; j--) {
            uint16_t x = v[j];
            v[j] = v[j - 1], v[j - 1] = x;
        }
    return v[s->iv_n / 2];
}

const char *ik_stick_state_name(ik_stick_state st)
{
    switch (st) {
    case STICK_OFF: return "off";
    case STICK_READY: return "ready";
    case STICK_ABSENT: return "absent";
    default: return "starting";
    }
}

const char *ik_stick_fail_name(unsigned f)
{
    static const char *const n[] = {"-", "send", "no_fa", "bad_fa", "no_aa", "fc", "enable", "storm"};
    return f < sizeof n / sizeof n[0] ? n[f] : "?";
}

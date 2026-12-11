/* docs/spec/stick.md test vectors 5-15 and 21 for firmware/keyboard/stick.c, over a simulated PS/2 stick. */
#include "../firmware/keyboard/pointer.h"
#include "../firmware/keyboard/stick.h"
#include "check.h"

/* ---- simulated hardware ---- */
static bool powered, rx_on, present = true, answer_ff = true;
static uint64_t now;
static uint8_t sent[64];
static unsigned nsent, power_ons;
static struct {
    uint8_t b;
    uint64_t t;
} q[256];
static unsigned qh, qt;
static uint32_t errors;
static uint64_t last_off, min_off_gap = ~0ull;

static void deliver(uint8_t b, uint64_t t) { q[qh % 256].b = b, q[qh % 256].t = t, qh++; }

void stick_hw_power(bool on)
{
    if (on && !powered) {
        power_ons++;
        if (last_off && now - last_off < min_off_gap)
            min_off_gap = now - last_off;
    }
    if (!on && powered)
        last_off = now;
    powered = on;
    if (!on)
        rx_on = false;
}
void stick_hw_rx(bool on)
{
    rx_on = on;
    qt = qh;
}
int stick_hw_send(uint8_t b)
{
    if (!powered || !present)
        return -1;
    sent[nsent++ % 64] = b;
    if (b == 0xFF && answer_ff) {
        deliver(0xFA, now + 2);
        deliver(0xAA, now + 400);
        deliver(0x00, now + 401);
    } else if (b == 0xF4) {
        deliver(0xFA, now + 2);
    }
    return 0;
}
bool stick_hw_get(uint8_t *b, uint64_t *t)
{
    if (qt == qh || q[qt % 256].t > now)
        return false;
    *b = q[qt % 256].b, *t = q[qt % 256].t;
    qt++;
    return true;
}
uint32_t stick_hw_frame_errors(void) { return errors; }
uint32_t stick_hw_edges(void) { return 0; }
uint32_t stick_hw_bytes(void) { return 0; }
unsigned stick_hw_send_fail(void) { return 0; }
bool stick_hw_overflowed(void) { return false; }

/* ---- motion capture ---- */
static int32_t mx, my, nmotion;
static void motion(int32_t x, int32_t y, uint64_t t)
{
    (void)t;
    mx = x, my = y, nmotion++;
}

static int tap_events, tap_state;
static void tap(bool down) { tap_events++, tap_state = down; }

static ik_stick S;
static void run_until(uint64_t t)
{
    while (now < t) {
        now++;
        ik_stick_step(&S, now, motion);
    }
}

static void packet(const uint8_t *p, unsigned n, unsigned gap_after)
{
    for (unsigned i = 0; i < n; i++)
        deliver(p[i], now + 1 + i);
    run_until(now + n + 1 + gap_after);
}

int main(void)
{
    /* decode vectors 7-12 */
    int32_t dx, dy;
    CHECK(ik_stick_decode((const uint8_t[]){0x08, 0x00, 0x00}, &dx, &dy) && dx == 0 && dy == 0);
    CHECK(ik_stick_decode((const uint8_t[]){0x18, 0xFB, 0x05}, &dx, &dy) && dx == -5 && dy == 5);
    CHECK(ik_stick_decode((const uint8_t[]){0x28, 0x03, 0xF6}, &dx, &dy) && dx == 3 && dy == -10);
    CHECK(ik_stick_decode((const uint8_t[]){0x09, 0x00, 0x00}, &dx, &dy) && dx == 0 && dy == 0);
    CHECK(!ik_stick_decode((const uint8_t[]){0x08, 0x51, 0x00}, &dx, &dy));
    CHECK(!ik_stick_decode((const uint8_t[]){0x18, 0xAF, 0x00}, &dx, &dy));
    CHECK(ik_stick_decode((const uint8_t[]){0x08, 0x50, 0x00}, &dx, &dy) && dx == 80);
    CHECK(!ik_stick_decode((const uint8_t[]){0x48, 0x10, 0x00}, &dx, &dy));
    CHECK(!ik_stick_decode((const uint8_t[]){0x03, 0x00, 0x00}, &dx, &dy));

    /* vector 5: init transcript */
    ik_stick_init(&S);
    now = 1000;
    ik_stick_start(&S, now);
    CHECK(powered && rx_on && S.state == STICK_POWERING);
    deliver(0xAA, now + 300); /* spontaneous power-on self-test output is discarded */
    deliver(0x00, now + 301);
    run_until(1000 + 1199);
    CHECK(nsent == 0);
    run_until(1000 + 1200);
    CHECK(nsent == 1 && sent[0] == 0xFF && S.state == STICK_RESET);
    run_until(now + 410);
    CHECK(nsent == 2 && sent[1] == 0xF4 && S.id == 0 && S.state == STICK_SETTLE); /* F4's FA came 2 ms later */
    deliver(0x08, now + 10); /* discarded in the 100 ms settle */
    run_until(now + 100);
    CHECK(S.state == STICK_READY && nmotion == 0);
    CHECK(ik_stick_state_name(S.state)[0] == 'r');

    /* vectors 8, 9: orientation (pointer x = -dx, y = +dy) */
    packet((const uint8_t[]){0x18, 0xFB, 0x05}, 3, 10);
    CHECK(nmotion == 1 && mx == 5 && my == 5);
    packet((const uint8_t[]){0x28, 0x03, 0xF6}, 3, 10);
    CHECK(nmotion == 2 && mx == -3 && my == -10);
    /* vector 10: the tap (left bit) is a key press, motion unaffected; the next packet without it releases it */
    ik_stick_tap_hook = tap;
    packet((const uint8_t[]){0x09, 0x00, 0x00}, 3, 10);
    CHECK(nmotion == 3 && mx == 0 && my == 0 && tap_events == 1 && tap_state == 1 && S.taps == 1);
    packet((const uint8_t[]){0x09, 0x00, 0x00}, 3, 10); /* still held: no new event */
    CHECK(tap_events == 1);
    packet((const uint8_t[]){0x08, 0x00, 0x00}, 3, 10);
    CHECK(tap_events == 2 && tap_state == 0 && S.taps == 1);
    nmotion = 3;
    /* right and middle bits are ignored */
    packet((const uint8_t[]){0x0E, 0x00, 0x00}, 3, 10);
    CHECK(tap_events == 2);
    nmotion = 3;
    /* vectors 11, 12: dropped */
    uint32_t d0 = S.dropped;
    packet((const uint8_t[]){0x08, 0x51, 0x00}, 3, 10);
    packet((const uint8_t[]){0x48, 0x10, 0x00}, 3, 10);
    CHECK(nmotion == 3 && S.dropped == d0 + 2);
    /* vector 13: a byte with bit 3 clear cannot start a packet */
    packet((const uint8_t[]){0x03, 0x18, 0xFB, 0x05}, 4, 10);
    CHECK(nmotion == 4 && mx == 5 && my == 5);
    /* vector 14: a 6 ms gap drops the partial packet */
    deliver(0x18, now + 1);
    deliver(0xFB, now + 2);
    run_until(now + 9);
    packet((const uint8_t[]){0x08, 0x02, 0x01}, 3, 10);
    CHECK(nmotion == 5 && mx == -2 && my == 1);
    /* vector 15: AA 00 = self-reset: F4 again, no motion, back to ready */
    unsigned ns = nsent;
    packet((const uint8_t[]){0xAA, 0x00}, 2, 10);
    CHECK(nsent == ns + 1 && sent[ns % 64] == 0xF4 && nmotion == 5 && S.state == STICK_READY);
    CHECK(S.max_m == 10);
    CHECK(ik_stick_interval_ms(&S) > 0);

    /* a tap held while the stick is re-initialized is released */
    packet((const uint8_t[]){0x09, 0x00, 0x00}, 3, 10);
    CHECK(tap_state == 1);
    ik_stick_reinit(&S, now);
    CHECK(tap_state == 0);
    run_until(now + 500 + 1200 + 800); /* off, power-up wait, self-test (400 ms), settle */
    CHECK(S.state == STICK_READY);

    /* vector 6: absent stick: 3 attempts, >= 500 ms apart, then absent; a retry every 10 s */
    present = false;
    ik_stick_reinit(&S, now);
    unsigned p0 = power_ons, a0 = S.total_attempts;
    run_until(now + 3 * (500 + 1200) + 100);
    CHECK(S.state == STICK_ABSENT && S.total_attempts == a0 + 3 && power_ons == p0 + 3 && !powered);
    CHECK(S.fail == STICK_FAIL_SEND);
    CHECK(min_off_gap >= 500);
    run_until(now + 10000 + 1300);
    CHECK(power_ons == p0 + 4 && S.state == STICK_ABSENT);
    /* the stick comes back: the next retry finds it */
    present = true;
    run_until(now + 10000 + 1200 + 600);
    CHECK(S.state == STICK_READY);
    /* no reply to FF (seen on the JIS unit): as stock, F4 follows after 1 s and the stick is used; noted */
    answer_ff = false;
    ik_stick_reinit(&S, now);
    run_until(now + 500 + 1200 + 2);
    CHECK(S.state == STICK_RESET);
    ns = nsent;
    run_until(now + 1001);
    CHECK(nsent == ns + 1 && sent[ns % 64] == 0xF4);
    run_until(now + 200);
    CHECK(S.state == STICK_READY && S.fail == STICK_FAIL_NO_FA && S.seen_n == 1 && S.seen[0] == 0xFA);
    answer_ff = true;
    /* interrupt storm: off, absent */
    run_until(now + 3000);
    CHECK(S.state == STICK_READY);
    errors += 5000;
    run_until(now + 1100);
    CHECK(S.state == STICK_ABSENT && !powered);

    /* vector 21 (on the plateau): one full-push packet, then silence: 1,680 counts/s for 15 ms = 25 counts */
    ik_pointer pt;
    const ik_pointer_params P = IK_POINTER_DEFAULTS;
    ik_pointer_init(&pt, &P);
    ik_pointer_cfg c = {5, true, false, false, false};
    ik_pointer_out o;
    long sum = 0;
    ik_pointer_input(&pt, &c, 48, -64, 5000);
    for (uint64_t t = 5001; t < 5100; t++) {
        ik_pointer_tick(&pt, &c, t, &o);
        sum += (long)o.x * o.x + (long)o.y * o.y > 0 ? 1 : 0;
    }
    ik_pointer_stop(&pt);
    ik_pointer_input(&pt, &c, 0, 80, 6000);
    long ys = 0;
    for (uint64_t t = 6001; t < 6100; t++) {
        ik_pointer_tick(&pt, &c, t, &o);
        ys += o.y;
    }
    CHECK(ys == 25);
    CHECK(sum > 0);
    TEST_DONE("test_stick");
}

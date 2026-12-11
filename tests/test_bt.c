/* bluetooth.md and power.md test vectors against firmware/bt/bt.c, with the spec's nRF52 emulator model. */
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include "../firmware/bt/bt.h"
#include "check.h"

/* ---------------------------------------------------------------------------------- port + emulator */

#define LOG_MAX 512
static struct {
    uint8_t b[BT_FRAME_MAX];
    unsigned n;
    uint64_t t;
} sent[LOG_MAX];
static unsigned nsent;
static int pb6_low;
static uint64_t pb6_low_at, pb6_high_at, now;
static int tx_refuse;

int bt_port_tx(const uint8_t *f, unsigned n)
{
    if (tx_refuse)
        return -1;
    if (nsent < LOG_MAX) {
        memcpy(sent[nsent].b, f, n);
        sent[nsent].n = n;
        sent[nsent].t = now;
        nsent++;
    }
    return 0;
}

void bt_port_pb6(int low)
{
    if (low && !pb6_low)
        pb6_low_at = now;
    if (!low && pb6_low)
        pb6_high_at = now;
    pb6_low = low;
}

/* Emulator (bluetooth.md "nRF52 emulator model"): replies scheduled at a future time. */
static struct {
    int on;
    uint64_t boot_at;      /* sends its boot announcement at this time (0 = done) */
    uint8_t mask;
    unsigned slot;
    int connected;
    unsigned handled;      /* frames from the firmware already looked at */
    struct {
        uint64_t t;
        uint8_t b[12];
        unsigned n;
    } out[64];
    unsigned nout;
    int auto_connect;      /* 01 00 n on a paired slot connects after 300 ms */
} emu;

static void emu_send_at(uint64_t t, const uint8_t *b, unsigned n)
{
    if (emu.nout < 64) {
        emu.out[emu.nout].t = t;
        memcpy(emu.out[emu.nout].b, b, n);
        emu.out[emu.nout].n = n;
        emu.nout++;
    }
}

#define EMU(t, ...)                                                                                                    \
    do {                                                                                                               \
        const uint8_t e_[] = {__VA_ARGS__};                                                                            \
        emu_send_at((t), e_, sizeof e_);                                                                               \
    } while (0)

static void emu_announce(uint64_t t)
{
    EMU(t, 0xFA, 0x08, 0x04, 0x04, 0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xC6);
    EMU(t, 0xFA, 0x06, 0x04, 0x03, 0x30, 0x32, 0x30, 0x31);
    EMU(t, 0xFA, 0x04, 0x04, 0x06, 0x05, emu.mask);
}

static void emu_link(uint64_t t, uint8_t s) { EMU(t, 0xFA, 0x04, 0x04, 0x06, s, 0x00); }

static void emu_handle(const uint8_t *f, unsigned n)
{
    if (!emu.on || emu.boot_at || n < 3 || f[0] != 0xFD || f[2] != 0x04)
        return;
    uint8_t c = f[3], s = f[4];
    if (c == 0x03 && s == 0x00)
        EMU(now + 1, 0xFA, 0x06, 0x04, 0x03, 0x30, 0x32, 0x30, 0x31);
    else if (c == 0x04 && s == 0x00)
        EMU(now + 1, 0xFA, 0x08, 0x04, 0x04, 0xA1, 0xB2, 0xC3, 0xD4, 0xE5, 0xC6);
    else if (c == 0x06 && s == 0x05)
        EMU(now + 1, 0xFA, 0x04, 0x04, 0x06, 0x05, emu.mask);
    else if (c == 0x01 && s == 0x00 && n >= 6) {
        emu.slot = f[5];
        if (emu.mask >> (f[5] - 1) & 1) {
            emu_link(now + 1, 0x00);
            if (emu.auto_connect) {
                emu_link(now + 300, 0x02);
                emu_link(now + 450, 0x02);
                emu.connected = 1;
            }
        }
    } else if (c == 0x01 && s == 0x02 && n >= 6) {
        emu.slot = f[5];
        emu.mask &= (uint8_t)~(1u << (f[5] - 1));
        emu_link(now + 1, 0x00);
    } else if (c == 0x01 && s == 0x06) {
        if (emu.connected) {
            emu_link(now + 1, 0x04);
            emu_link(now + 151, 0x04);
        }
        emu.connected = 0;
    }
}

/* Advances time to t, 1 ms at a time: firmware step, emulator replies, emulator reads the firmware's frames. */
static void run_until(ik_bt *bt, uint64_t t)
{
    while (now < t) {
        now++;
        if (emu.on && emu.boot_at && now >= emu.boot_at) {
            emu.boot_at = 0;
            emu_announce(now);
        }
        for (unsigned i = 0; i < emu.nout;) {
            if (emu.out[i].t <= now) {
                for (unsigned k = 0; k < emu.out[i].n; k++)
                    ik_bt_rx(bt, emu.out[i].b[k], now);
                memmove(&emu.out[i], &emu.out[i + 1], (emu.nout - i - 1) * sizeof emu.out[0]);
                emu.nout--;
            } else {
                i++;
            }
        }
        ik_bt_step(bt, now);
        while (emu.handled < nsent) {
            emu_handle(sent[emu.handled].b, sent[emu.handled].n);
            emu.handled++;
        }
    }
}

static void reset_world(void)
{
    nsent = 0;
    now = 0;
    pb6_low = 0;
    tx_refuse = 0;
    memset(&emu, 0, sizeof emu);
    emu.on = 1;
    emu.auto_connect = 1;
}

/* Index of the first frame sent at or after index from that equals b, or -1. */
static int find(unsigned from, const uint8_t *b, unsigned n)
{
    for (unsigned i = from; i < nsent; i++)
        if (sent[i].n == n && !memcmp(sent[i].b, b, n))
            return (int)i;
    return -1;
}
#define FIND(from, ...)                                                                                                \
    ({                                                                                                                 \
        const uint8_t f_[] = {__VA_ARGS__};                                                                            \
        find((from), f_, sizeof f_);                                                                                   \
    })

static unsigned count_frames(const uint8_t *b, unsigned n)
{
    unsigned c = 0;
    for (unsigned i = 0; i < nsent; i++)
        c += sent[i].n == n && !memcmp(sent[i].b, b, n);
    return c;
}

/* A started, present link with mask m on output USB. */
static void bring_up(ik_bt *bt, uint8_t m)
{
    reset_world();
    emu.mask = m;
    ik_bt_init(bt, 0);
    run_until(bt, 1500);
    CHECK(bt->present);
}

/* ------------------------------------------------------------------------------------------------- tests */

static void battery_vectors(void)
{
    const uint16_t s1[10] = {620, 621, 622, 619, 640, 600, 620, 621, 620, 622};
    CHECK_EQ_U(ik_batt_m(s1), 620);
    CHECK_EQ_U(ik_batt_cv(620), 419);
    CHECK_EQ_U(ik_batt_band(false, 419), 1);
    CHECK_EQ_U(ik_batt_cv(600), 406);
    CHECK_EQ_U(ik_batt_band(false, 406), 0);
    CHECK_EQ_U(ik_batt_cv(700), 474);
    CHECK_EQ_U(ik_batt_band(false, 474), 3);
    CHECK_EQ_U(ik_batt_cv(630), 426);
    CHECK_EQ_U(ik_batt_cv(590), 399);
    /* band edges in samples */
    CHECK_EQ_U(ik_batt_band(false, ik_batt_cv(681)), 3);
    CHECK_EQ_U(ik_batt_band(false, ik_batt_cv(680)), 2);
    CHECK_EQ_U(ik_batt_band(false, ik_batt_cv(652)), 2);
    CHECK_EQ_U(ik_batt_band(false, ik_batt_cv(651)), 1);
    CHECK_EQ_U(ik_batt_band(false, ik_batt_cv(607)), 1);
    CHECK_EQ_U(ik_batt_band(false, ik_batt_cv(606)), 0);
    CHECK_EQ_U(ik_batt_band(true, 0), 4);
}

static void parser_vector(void)
{
    ik_bt bt;
    reset_world();
    emu.on = 0;
    ik_bt_init(&bt, 0);
    /* vector 14a: 00 FA 00 FA 06 04 03 30 32 30 31 -> one version frame */
    const uint8_t a[] = {0x00, 0xFA, 0x00, 0xFA, 0x06, 0x04, 0x03, 0x30, 0x32, 0x30, 0x31};
    for (unsigned i = 0; i < sizeof a; i++)
        ik_bt_rx(&bt, a[i], 1);
    CHECK_EQ_U(bt.rx_frames, 1);
    CHECK(!strcmp(bt.version, "0201"));
    CHECK(bt.present);
    /* vector 14b: a frame cut by 6 ms of silence is abandoned; the next frame is taken */
    const uint8_t b[] = {0xFA, 0x06, 0x04, 0x03, 0x30, 0x32};
    for (unsigned i = 0; i < sizeof b; i++)
        ik_bt_rx(&bt, b[i], 10);
    const uint8_t c[] = {0xFA, 0x03, 0x04, 0x05, 0x01};
    for (unsigned i = 0; i < sizeof c; i++)
        ik_bt_rx(&bt, c[i], 16);
    CHECK_EQ_U(bt.rx_frames, 2);
    CHECK(bt.passkey);
    /* vector 14c: unknown type dropped and counted */
    uint32_t dropped = bt.rx_dropped;
    const uint8_t d[] = {0xFA, 0x04, 0x07, 0x01, 0x02, 0x03};
    for (unsigned i = 0; i < sizeof d; i++)
        ik_bt_rx(&bt, d[i], 20);
    CHECK_EQ_U(bt.rx_frames, 2);
    CHECK(bt.rx_dropped > dropped);
}

static void startup_vectors(void)
{
    ik_bt bt;
    /* vector 16: PB6 low 10 ms; first address query >= 1,000 ms after release */
    reset_world();
    emu.on = 0;
    ik_bt_init(&bt, 0);
    CHECK(pb6_low);
    run_until(&bt, 3000);
    CHECK(!pb6_low);
    CHECK_EQ_U(pb6_high_at - pb6_low_at, 10);
    int q = FIND(0, 0xFD, 0x03, 0x04, 0x04, 0x00);
    CHECK(q == 0);
    CHECK(sent[q].t >= pb6_high_at + 1000);
    /* vector 15: before present only address queries, once a second; BT 2 sends nothing yet */
    ik_bt_select(&bt, 2, now);
    run_until(&bt, 5000);
    CHECK(nsent >= 3);
    for (unsigned i = 0; i < nsent; i++)
        CHECK(sent[i].n == 5 && sent[i].b[3] == 0x04 && sent[i].b[4] == 0x00);
    CHECK(sent[1].t - sent[0].t == 1000);
    /* the nRF52 appears (mask: slots 1, 2): version, mask, then reconnect 2 */
    emu.on = 1;
    emu.mask = 0x03;
    emu.auto_connect = 1;
    unsigned mark = nsent;
    run_until(&bt, 7000);
    CHECK(bt.present);
    int v = FIND(mark, 0xFD, 0x03, 0x04, 0x03, 0x00);
    int m = FIND(mark, 0xFD, 0x03, 0x04, 0x06, 0x05);
    int r = FIND(mark, 0xFD, 0x04, 0x04, 0x01, 0x00, 0x02);
    CHECK(v >= 0 && m > v && r > m);
    CHECK(bt.connected && bt.output == 2);
    CHECK_EQ_U(bt.mask, 3);
    /* after presence the address queries stop */
    unsigned q_before = count_frames((const uint8_t[]){0xFD, 0x03, 0x04, 0x04, 0x00}, 5);
    run_until(&bt, 12000);
    CHECK_EQ_U(count_frames((const uint8_t[]){0xFD, 0x03, 0x04, 0x04, 0x00}, 5), q_before);

    /* slow nRF52 (boot 3.6 s): its own announcement ends the retries; output USB -> 01 06 */
    reset_world();
    emu.mask = 0x01;
    emu.on = 1;
    emu.boot_at = 3600;
    /* the emulator stays silent to queries until it has booted */
    ik_bt_init(&bt, 0);
    run_until(&bt, 3500);
    CHECK(!bt.present);
    run_until(&bt, 4000);
    CHECK(bt.present);
    CHECK(FIND(0, 0xFD, 0x03, 0x04, 0x01, 0x06) >= 0); /* USB at start-up: disconnect */
    CHECK_EQ_U(bt.output, 0);
}

static void control_vectors(void)
{
    ik_bt bt;
    /* vector 5: BT 3 on a paired slot */
    bring_up(&bt, 0x07);
    unsigned mark = nsent;
    ik_bt_select(&bt, 3, now);
    run_until(&bt, now + 1000);
    CHECK(FIND(mark, 0xFD, 0x04, 0x04, 0x01, 0x00, 0x03) >= 0);
    CHECK(bt.connected);
    /* vector 7: output USB */
    mark = nsent;
    ik_bt_select(&bt, 0, now);
    run_until(&bt, now + 100);
    CHECK(FIND(mark, 0xFD, 0x03, 0x04, 0x01, 0x06) >= 0);
    CHECK(!bt.connected && bt.output == 0);

    /* vector 6: Pair 2: 01 06, >= 20 ms later 01 02 02 */
    mark = nsent;
    CHECK(ik_bt_pair(&bt, 2, now) == 0);
    run_until(&bt, now + 100);
    int d = FIND(mark, 0xFD, 0x03, 0x04, 0x01, 0x06);
    int p = FIND(mark, 0xFD, 0x04, 0x04, 0x01, 0x02, 0x02);
    CHECK(d >= 0 && p > d && sent[p].t - sent[d].t >= 20);
    CHECK(bt.pairing && bt.output == 2);
    /* host pairs: connected; pairing ends; mask queried */
    emu.mask |= 0x02;
    emu_link(now + 5, 0x02);
    mark = nsent;
    run_until(&bt, now + 300);
    CHECK(bt.connected && !bt.pairing);
    CHECK(FIND(mark, 0xFD, 0x03, 0x04, 0x06, 0x05) >= 0);

    /* pairing times out after 180 s */
    CHECK(ik_bt_pair(&bt, 4, now) == 0);
    uint64_t t0 = now;
    run_until(&bt, t0 + 179000);
    CHECK(bt.pairing);
    run_until(&bt, t0 + 181000);
    CHECK(!bt.pairing);

    /* BT n on an unpaired slot: 01 06, output n, not connected */
    bring_up(&bt, 0x01);
    mark = nsent;
    ik_bt_select(&bt, 3, now);
    run_until(&bt, now + 100);
    CHECK(FIND(mark, 0xFD, 0x03, 0x04, 0x01, 0x06) >= 0);
    CHECK(FIND(mark, 0xFD, 0x04, 0x04, 0x01, 0x00, 0x03) < 0);
    CHECK(bt.output == 3 && !bt.connected);

    /* pairing refused at or below 4.10 V on battery */
    ik_bt_battery(&bt, false, 410);
    CHECK(ik_bt_pair(&bt, 1, now) == -1);
    ik_bt_battery(&bt, false, 411);
    CHECK(ik_bt_pair(&bt, 1, now) == 0);

    /* a link that comes up while USB is selected is dropped */
    bring_up(&bt, 0x01);
    mark = nsent;
    emu_link(now + 1, 0x02);
    run_until(&bt, now + 50);
    CHECK(FIND(mark, 0xFD, 0x03, 0x04, 0x01, 0x06) >= 0);

    /* disconnected while on slot 1: reconnect 2 s later, then every 30 s */
    bring_up(&bt, 0x01);
    ik_bt_select(&bt, 1, now);
    run_until(&bt, now + 1000);
    CHECK(bt.connected);
    emu.auto_connect = 0;
    emu_link(now + 1, 0x04);
    uint64_t lost = now + 1;
    mark = nsent;
    run_until(&bt, lost + 1990);
    CHECK(FIND(mark, 0xFD, 0x04, 0x04, 0x01, 0x00, 0x01) < 0);
    run_until(&bt, lost + 2100);
    int r1 = FIND(mark, 0xFD, 0x04, 0x04, 0x01, 0x00, 0x01);
    CHECK(r1 >= 0);
    run_until(&bt, lost + 2100 + 30000);
    CHECK(FIND((unsigned)r1 + 1, 0xFD, 0x04, 0x04, 0x01, 0x00, 0x01) >= 0);

    /* vector 8: unpair 4, clear all */
    bring_up(&bt, 0x0F);
    mark = nsent;
    ik_bt_unpair(&bt, 4);
    run_until(&bt, now + 3000);
    CHECK(FIND(mark, 0xFD, 0x04, 0x04, 0x01, 0x04, 0x04) >= 0);
    mark = nsent;
    ik_bt_unpair(&bt, 0);
    run_until(&bt, now + 3000);
    CHECK(FIND(mark, 0xFD, 0x04, 0x04, 0x01, 0x05, 0x01) >= 0);
}

static void battery_link_vectors(void)
{
    ik_bt bt;
    /* vector 4: 4.37 V -> 01 B5; on USB -> 02 58, on a battery request */
    bring_up(&bt, 0x01);
    ik_bt_battery(&bt, false, 437);
    ik_bt_select(&bt, 1, now);
    unsigned mark = nsent;
    run_until(&bt, now + 1000);
    CHECK(FIND(mark, 0xFD, 0x05, 0x04, 0x06, 0x06, 0x01, 0xB5) >= 0); /* sent on connection */
    ik_bt_battery(&bt, true, 0);
    mark = nsent;
    run_until(&bt, now + 100); /* band change -> sent */
    CHECK(FIND(mark, 0xFD, 0x05, 0x04, 0x06, 0x06, 0x02, 0x58) >= 0);
    mark = nsent;
    EMU(now + 1, 0xFA, 0x04, 0x04, 0x06, 0x06, 0x00); /* battery request */
    run_until(&bt, now + 100);
    CHECK(FIND(mark, 0xFD, 0x05, 0x04, 0x06, 0x06, 0x02, 0x58) >= 0);
}

static uint8_t nkro[22];
static void key(unsigned u, int down)
{
    if (down)
        nkro[1 + u / 8] |= (uint8_t)(1u << (u % 8));
    else
        nkro[1 + u / 8] &= (uint8_t)~(1u << (u % 8));
}

static void hid_vectors(void)
{
    ik_bt bt;
    bring_up(&bt, 0x01);
    ik_bt_select(&bt, 1, now);
    run_until(&bt, now + 1000);
    CHECK(ik_bt_ready(&bt));
    memset(nkro, 0, sizeof nkro);
    /* vector 9 */
    unsigned mark = nsent;
    key(0x04, 1);
    CHECK(ik_bt_keyboard(&bt, nkro, 22, now));
    run_until(&bt, now + 3);
    key(0x04, 0);
    CHECK(ik_bt_keyboard(&bt, nkro, 22, now));
    CHECK(FIND(mark, 0xFD, 0x09, 0x01, 0x00, 0x00, 0x04, 0, 0, 0, 0, 0) >= 0);
    CHECK(FIND(mark, 0xFD, 0x09, 0x01, 0x00, 0x00, 0, 0, 0, 0, 0, 0) >= 0);
    run_until(&bt, now + 3);
    nkro[0] = 0x02;
    key(0x04, 1);
    mark = nsent;
    CHECK(ik_bt_keyboard(&bt, nkro, 22, now));
    CHECK(FIND(mark, 0xFD, 0x09, 0x01, 0x02, 0x00, 0x04, 0, 0, 0, 0, 0) >= 0);
    nkro[0] = 0;
    key(0x04, 0);
    run_until(&bt, now + 3);
    CHECK(ik_bt_keyboard(&bt, nkro, 22, now));
    /* pacing: a second report within 2 ms waits */
    key(0x05, 1);
    CHECK(!ik_bt_keyboard(&bt, nkro, 22, now));
    run_until(&bt, now + 2);
    CHECK(ik_bt_keyboard(&bt, nkro, 22, now));
    key(0x05, 0);
    run_until(&bt, now + 3);
    CHECK(ik_bt_keyboard(&bt, nkro, 22, now));

    /* vector 10: seven keys a s d f g h j, press order kept; releasing s lets j in */
    const uint8_t order[7] = {0x04, 0x16, 0x07, 0x09, 0x0A, 0x0B, 0x0D};
    for (unsigned i = 0; i < 7; i++) {
        run_until(&bt, now + 3);
        key(order[i], 1);
        CHECK(ik_bt_keyboard(&bt, nkro, 22, now));
    }
    CHECK(!memcmp(bt.kbd_sent + 2, (const uint8_t[]){0x04, 0x16, 0x07, 0x09, 0x0A, 0x0B}, 6));
    run_until(&bt, now + 3);
    key(0x16, 0);
    CHECK(ik_bt_keyboard(&bt, nkro, 22, now));
    CHECK(!memcmp(bt.kbd_sent + 2, (const uint8_t[]){0x04, 0x07, 0x09, 0x0A, 0x0B, 0x0D}, 6));
    memset(nkro, 0, sizeof nkro);
    run_until(&bt, now + 3);
    CHECK(ik_bt_keyboard(&bt, nkro, 22, now));

    /* vector 11: mouse */
    run_until(&bt, now + 20);
    mark = nsent;
    ik_bt_mouse(&bt, 0, 5, -3, 0, 0, now);
    CHECK(FIND(mark, 0xFD, 0x06, 0x02, 0x00, 0x05, 0xFD, 0x00, 0x00) >= 0);
    run_until(&bt, now + 10);
    mark = nsent;
    ik_bt_mouse(&bt, 1, 0, 0, 0, 0, now);
    CHECK(FIND(mark, 0xFD, 0x06, 0x02, 0x01, 0x00, 0x00, 0x00, 0x00) >= 0);
    ik_bt_mouse(&bt, 0, 0, 0, 0, 0, now); /* button release goes at once */
    run_until(&bt, now + 10);
    mark = nsent;
    ik_bt_mouse(&bt, 0, 300, 0, 0, 0, now);
    run_until(&bt, now + 10);
    ik_bt_mouse(&bt, 0, 0, 0, 0, 0, now);
    run_until(&bt, now + 10);
    ik_bt_mouse(&bt, 0, 0, 0, 0, 0, now);
    CHECK(FIND(mark, 0xFD, 0x06, 0x02, 0x00, 127, 0, 0, 0) >= 0);
    CHECK(FIND(mark, 0xFD, 0x06, 0x02, 0x00, 46, 0, 0, 0) >= 0);
    CHECK_EQ_U(count_frames((const uint8_t[]){0xFD, 0x06, 0x02, 0x00, 127, 0, 0, 0}, 8), 2);

    /* vector 12: consumer and system */
    mark = nsent;
    ik_bt_consumer(&bt, 0x00CD);
    ik_bt_consumer(&bt, 0);
    ik_bt_system(&bt, 0x0081);
    ik_bt_system(&bt, 0);
    CHECK(FIND(mark, 0xFD, 0x03, 0x03, 0xCD, 0x00) >= 0);
    CHECK(FIND(mark, 0xFD, 0x03, 0x03, 0x00, 0x00) >= 0);
    CHECK(FIND(mark, 0xFD, 0x03, 0x06, 0x81, 0x00) >= 0);
    CHECK(FIND(mark, 0xFD, 0x03, 0x06, 0x00, 0x00) >= 0);

    /* leaving Bluetooth releases what is held */
    run_until(&bt, now + 3);
    key(0x04, 1);
    CHECK(ik_bt_keyboard(&bt, nkro, 22, now));
    mark = nsent;
    ik_bt_select(&bt, 0, now);
    CHECK(FIND(mark, 0xFD, 0x09, 0x01, 0x00, 0x00, 0, 0, 0, 0, 0, 0) >= 0);
    /* not connected: dropped */
    mark = nsent;
    key(0x05, 1);
    CHECK(ik_bt_keyboard(&bt, nkro, 22, now));
    CHECK_EQ_U(nsent, mark);
    memset(nkro, 0, sizeof nkro);
}

static void passkey_vector(void)
{
    ik_bt bt;
    bring_up(&bt, 0x00);
    CHECK(ik_bt_pair(&bt, 1, now) == 0);
    run_until(&bt, now + 100);
    EMU(now + 1, 0xFA, 0x03, 0x04, 0x05, 0x01);
    run_until(&bt, now + 10);
    CHECK(ik_bt_passkey_active(&bt));
    unsigned mark = nsent;
    const uint16_t keys[] = {0x1E, 0x1F, 0x2A, 0x1F, 0x20, 0x21, 0x22, 0x23, 0x04 /* swallowed */};
    for (unsigned i = 0; i < sizeof keys / sizeof keys[0]; i++) {
        ik_bt_passkey_key(&bt, keys[i], now);
        run_until(&bt, now + 25);
    }
    const uint8_t want[8] = {0x1E, 0x1F, 0x2A, 0x1F, 0x20, 0x21, 0x22, 0x23};
    int at = (int)mark;
    for (unsigned i = 0; i < 8; i++) {
        at = FIND((unsigned)at, 0xFD, 0x03, 0x04, 0x05, want[i]);
        CHECK(at >= 0);
        if (at < 0)
            break;
        at++;
    }
    CHECK(FIND(mark, 0xFD, 0x03, 0x04, 0x05, 0x04) < 0);
    EMU(now + 1, 0xFA, 0x03, 0x04, 0x05, 0x00);
    run_until(&bt, now + 10);
    CHECK(!ik_bt_passkey_active(&bt));
}

static void reboot_vector(void)
{
    /* the nRF52 resets while we run: its unasked announcement restarts from step 6 (reconnect to slot 1) */
    ik_bt bt;
    bring_up(&bt, 0x01);
    ik_bt_select(&bt, 1, now);
    run_until(&bt, now + 1000);
    CHECK(bt.connected);
    unsigned mark = nsent;
    emu.connected = 0;
    emu_announce(now + 1);
    run_until(&bt, now + 1000);
    CHECK(FIND(mark, 0xFD, 0x03, 0x04, 0x03, 0x00) >= 0);
    CHECK(FIND(mark, 0xFD, 0x04, 0x04, 0x01, 0x00, 0x01) >= 0);
    CHECK(bt.connected);
}

int main(void)
{
    battery_vectors();
    parser_vector();
    startup_vectors();
    control_vectors();
    battery_link_vectors();
    hid_vectors();
    passkey_vector();
    reboot_vector();
    printf("test_bt          %d checks, %d failed\n", ik_checks, ik_failures);
    return ik_failures != 0;
}

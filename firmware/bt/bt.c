/* Bluetooth link to the nRF52: docs/spec/bluetooth.md. See bt.h. */
#include "bt.h"

#include <string.h>

#define SYNC_TX 0xFDu
#define SYNC_RX 0xFAu
#define LEN_MAX 34u
#define GAP_MS 5u
#define REPLY_MS 200u
#define CMD_GAP_MS 20u
#define ERASE_GAP_MS 1500u
#define PB6_MS 10u
#define BOOT_WAIT_MS 1000u
#define QUERY_FAST_MS 1000u
#define QUERY_FAST_FOR_MS 30000u
#define QUERY_SLOW_MS 5000u
#define PAIR_MS 180000u
#define PASSKEY_MS 60000u
#define RECONNECT_FIRST_MS 2000u
#define RECONNECT_MS 30000u
#define MOUSE_MS 10u
#define HID_GAP_MS 2u

#define EXPECT_MASK 0x65u

/* --------------------------------------------------------------------------------------------- batteries */

int ik_batt_band(bool vbus, uint16_t cv)
{
    if (vbus)
        return 4;
    if (cv > 460)
        return 3;
    if (cv > 440)
        return 2;
    if (cv > 410)
        return 1;
    return 0;
}

unsigned ik_batt_m(const uint16_t s[10])
{
    unsigned t = 0, lo = s[0], hi = s[0];
    for (unsigned i = 0; i < 10; i++) {
        t += s[i];
        if (s[i] < lo)
            lo = s[i];
        if (s[i] > hi)
            hi = s[i];
    }
    return (t - lo - hi) >> 3;
}

/* V = m x 1.81 x 3.831 / 1024 (power.md), in whole centivolts, exact integer arithmetic. */
uint16_t ik_batt_cv(unsigned m) { return (uint16_t)((uint64_t)m * 693411u / 1024000u); }

/* -------------------------------------------------------------------------------------------- transmit */

static int send_frame(uint8_t type, const uint8_t *p, unsigned n)
{
    uint8_t f[BT_FRAME_MAX];
    f[0] = SYNC_TX;
    f[1] = (uint8_t)(n + 1u);
    f[2] = type;
    memcpy(f + 3, p, n);
    return bt_port_tx(f, n + 3u);
}

/* Queues a command (type 04). Before the nRF52 is present only the version and address queries are accepted. */
static void enqueue(ik_bt *bt, const uint8_t *b, unsigned n, uint8_t expect, uint16_t gap)
{
    bool query = n == 2 && b[1] == 0x00 && (b[0] == 0x03 || b[0] == 0x04);
    if (!bt->present && !query)
        return;
    if (bt->q_n == BT_CMDQ)
        return; /* full: dropped (the design keeps it far from full) */
    ik_bt_cmd *c = &bt->q[(bt->q_head + bt->q_n) % BT_CMDQ];
    memcpy(c->b, b, n);
    c->n = (uint8_t)n;
    c->expect = expect;
    c->gap_ms = gap;
    c->retries = (expect && !(b[0] == 0x04)) ? 1u : 0u; /* the address query repeats from start-up instead */
    bt->q_n++;
}

#define CMD(bt, expect, gap, ...)                                                                                     \
    do {                                                                                                               \
        const uint8_t b_[] = {__VA_ARGS__};                                                                            \
        enqueue((bt), b_, sizeof b_, (expect), (gap));                                                                 \
    } while (0)

static void cmd_disconnect(ik_bt *bt) { CMD(bt, 0, CMD_GAP_MS, 0x01, 0x06); }
static void cmd_mask(ik_bt *bt) { CMD(bt, EXPECT_MASK, 0, 0x06, 0x05); }

static void cmd_reconnect(ik_bt *bt, unsigned n)
{
    CMD(bt, 0, CMD_GAP_MS, 0x01, 0x00, (uint8_t)n);
    bt->slot = (uint8_t)n;
}

static void send_battery(ik_bt *bt)
{
    uint16_t v = bt->vbus ? 600u : bt->batt_cv;
    if (!v)
        return;
    CMD(bt, 0, CMD_GAP_MS, 0x06, 0x06, (uint8_t)(v >> 8), (uint8_t)v);
    bt->band_sent = ik_batt_band(bt->vbus, bt->batt_cv);
}

static void queue_step(ik_bt *bt, uint64_t now)
{
    if (bt->inflight) {
        if (now - bt->sent_at < REPLY_MS)
            return;
        ik_bt_cmd *c = &bt->q[bt->q_head];
        bt->inflight = false;
        if (c->retries) {
            c->retries--;
        } else {
            bt->cmd_timeouts++;
            bt->q_head = (bt->q_head + 1u) % BT_CMDQ;
            bt->q_n--;
        }
    }
    if (!bt->q_n || now < bt->hold_until)
        return;
    ik_bt_cmd *c = &bt->q[bt->q_head];
    if (send_frame(0x04, c->b, c->n))
        return; /* transmit queue full: try again next pass */
    if (c->expect) {
        bt->inflight = true;
        bt->sent_at = now;
    } else {
        bool erase = c->b[0] == 0x01 && (c->b[1] == 0x04 || c->b[1] == 0x05);
        bt->hold_until = now + (erase ? ERASE_GAP_MS : c->gap_ms);
        bt->q_head = (bt->q_head + 1u) % BT_CMDQ;
        bt->q_n--;
    }
}

static void reply_seen(ik_bt *bt, uint8_t expect, uint64_t now)
{
    if (!bt->inflight || bt->q[bt->q_head].expect != expect)
        return;
    bt->inflight = false;
    bt->q_head = (bt->q_head + 1u) % BT_CMDQ;
    bt->q_n--;
    bt->hold_until = now; /* the next command may follow at once */
}

/* -------------------------------------------------------------------------------------------- the link */

static bool slot_paired(const ik_bt *bt, unsigned n) { return bt->mask >= 0 && n && ((unsigned)bt->mask >> (n - 1u)) & 1u; }

/* Start-up step 7, and the link command for a control used before the nRF52 was present. */
static void route(ik_bt *bt, uint64_t now)
{
    bt->need_route = false;
    if (bt->output && bt->pairing) {
        cmd_disconnect(bt);
        CMD(bt, 0, CMD_GAP_MS, 0x01, 0x02, bt->output);
        bt->slot = bt->output;
    } else if (bt->output && slot_paired(bt, bt->output)) {
        cmd_reconnect(bt, bt->output);
        bt->reconnect_at = now + RECONNECT_MS;
    } else {
        cmd_disconnect(bt);
    }
}

/* Start-up step 6: version, then mask; the mask triggers step 7 (route). */
static void init_link(ik_bt *bt)
{
    CMD(bt, 0x03, 0, 0x03, 0x00);
    cmd_mask(bt);
    bt->need_route = true;
}

static void on_event(ik_bt *bt, const uint8_t *f, unsigned len, uint64_t now)
{
    /* f[0] = type 04, f[1] = cmd, ...; len counts type and payload */
    uint8_t cmd = f[1];
    bool asked = bt->inflight && bt->q[bt->q_head].expect == 0x04;
    if (!bt->present) { /* any well-formed event counts as present */
        bt->present = true;
        bt->phase = BT_PH_RUN;
        init_link(bt);
    } else if (cmd == 0x04 && len == 8 && !asked) {
        /* an address nobody asked for: the nRF52 has booted again; start over from step 6 */
        bt->connected = bt->advertising = bt->pairing = bt->passkey = false;
        init_link(bt);
    }
    switch (cmd) {
    case 0x03:
        if (len == 6) {
            memcpy(bt->version, f + 2, 4);
            bt->version[4] = 0;
        }
        reply_seen(bt, 0x03, now);
        break;
    case 0x04:
        if (len == 8) {
            memcpy(bt->addr, f + 2, 6);
            reply_seen(bt, 0x04, now);
        }
        break;
    case 0x05:
        if (len == 3 && f[2] <= 1) {
            bt->passkey = f[2] == 1;
            bt->passkey_last = now;
        }
        break;
    case 0x06:
        if (len < 3)
            break;
        switch (f[2]) {
        case 0x00:
        case 0x01:
            bt->advertising = true;
            break;
        case 0x02:
        case 0x03:
            bt->advertising = false;
            if (!bt->output) { /* a link that comes up while USB is selected is dropped (stock does too) */
                cmd_disconnect(bt);
                bt->connected = false;
                break;
            }
            if (!bt->connected) {
                bt->connected = true;
                bt->connected_at = now;
                bt->kbd_owed = true;
                bt->passkey = false;
                if (bt->pairing) {
                    bt->pairing = false;
                    cmd_mask(bt);
                }
                send_battery(bt);
            }
            break;
        case 0x04:
            if (bt->connected) {
                bt->connected = false;
                bt->reconnect_at = now + RECONNECT_FIRST_MS;
            }
            break;
        case 0x05:
            if (len >= 4) {
                bt->mask = f[3] & 0x0F;
                reply_seen(bt, EXPECT_MASK, now);
                if (bt->need_route)
                    route(bt, now);
            }
            break;
        case 0x06:
            send_battery(bt);
            break;
        default:
            break;
        }
        break;
    case 0x08:
        if (len == 3) {
            bt->rssi = (int8_t)f[2];
            bt->rssi_valid = true;
        }
        break;
    default:
        break;
    }
}

static void frame_done(ik_bt *bt, uint64_t now)
{
    const uint8_t *f = bt->rx + 2;
    unsigned len = bt->rx[1];
    bt->rx_n = 0;
    if (f[0] == 0x04 && len >= 2) {
        bt->rx_frames++;
        on_event(bt, f, len, now);
    } else if (f[0] == 0x05 && len == 33) {
        bt->rx_frames++; /* raw report: no Vial over Bluetooth, ignored */
    } else {
        bt->rx_dropped++;
    }
}

static void feed(ik_bt *bt, uint8_t byte, uint64_t now);

/* Abandons the frame in progress and hunts again from the byte after its sync. */
static void resync(ik_bt *bt, uint64_t now)
{
    uint8_t rest[BT_FRAME_MAX];
    unsigned n = bt->rx_n > 1 ? bt->rx_n - 1u : 0u;
    memcpy(rest, bt->rx + 1, n);
    bt->rx_n = 0;
    for (unsigned i = 0; i < n; i++)
        feed(bt, rest[i], now);
}

static void feed(ik_bt *bt, uint8_t byte, uint64_t now)
{
    if (bt->rx_n == 0) {
        if (byte == SYNC_RX)
            bt->rx[bt->rx_n++] = byte;
        return;
    }
    if (bt->rx_n == 1 && (byte == 0 || byte > LEN_MAX)) {
        bt->rx_dropped++;
        bt->rx_n = 0;
        feed(bt, byte, now); /* the byte after the dropped sync may itself be a sync */
        return;
    }
    bt->rx[bt->rx_n++] = byte;
    if (bt->rx_n >= 2u && bt->rx_n == bt->rx[1] + 2u)
        frame_done(bt, now);
}

void ik_bt_rx(ik_bt *bt, uint8_t byte, uint64_t now)
{
    if (bt->rx_n && now - bt->rx_last_ms > GAP_MS) {
        bt->rx_dropped++;
        resync(bt, now);
    }
    bt->rx_last_ms = now;
    feed(bt, byte, now);
}

void ik_bt_rx_error(ik_bt *bt)
{
    bt->rx_errors++;
    bt->rx_n = 0;
}

/* --------------------------------------------------------------------------------------- init and step */

void ik_bt_init(ik_bt *bt, uint64_t now)
{
    memset(bt, 0, sizeof *bt);
    bt->mask = -1;
    bt->band_sent = -1;
    bt->phase = BT_PH_PB6;
    bt->phase_at = now;
    bt_port_pb6(1);
}

void ik_bt_step(ik_bt *bt, uint64_t now)
{
    if (bt->rx_n && now - bt->rx_last_ms > GAP_MS) {
        bt->rx_dropped++;
        resync(bt, now);
    }
    switch (bt->phase) {
    case BT_PH_PB6:
        if (now - bt->phase_at >= PB6_MS) {
            bt_port_pb6(0);
            bt->phase = BT_PH_WAIT;
            bt->phase_at = now;
        }
        break;
    case BT_PH_WAIT:
        if (now - bt->phase_at >= BOOT_WAIT_MS) {
            bt->phase = BT_PH_QUERY;
            bt->query_from = bt->next_query = now;
        }
        break;
    case BT_PH_QUERY:
        if (now >= bt->next_query) {
            if (!bt->q_n)
                CMD(bt, 0x04, 0, 0x04, 0x00);
            bt->next_query = now + (now - bt->query_from < QUERY_FAST_FOR_MS ? QUERY_FAST_MS : QUERY_SLOW_MS);
        }
        break;
    case BT_PH_RUN:
        break;
    }
    if (bt->pairing && now >= bt->pair_until) {
        bt->pairing = false;
        bt->passkey = false;
        cmd_disconnect(bt);
    }
    if (bt->passkey && now - bt->passkey_last >= PASSKEY_MS)
        bt->passkey = false;
    if (bt->present && bt->output && !bt->connected && !bt->pairing && slot_paired(bt, bt->output) &&
        bt->reconnect_at && now >= bt->reconnect_at) {
        cmd_reconnect(bt, bt->output);
        bt->reconnect_at = now + RECONNECT_MS;
    }
    if (bt->connected && bt->band_sent != ik_batt_band(bt->vbus, bt->batt_cv))
        send_battery(bt);
    queue_step(bt, now);
}

/* ----------------------------------------------------------------------------------------------- controls */

static void leave(ik_bt *bt)
{
    ik_bt_release_all(bt);
    bt->pairing = false;
    bt->passkey = false;
}

void ik_bt_select(ik_bt *bt, unsigned which, uint64_t now)
{
    if (which > 4)
        return;
    if (which == 0) {
        leave(bt);
        bt->output = 0;
        bt->connected = false;
        cmd_disconnect(bt);
        return;
    }
    bool same_up = bt->output == which && bt->connected && bt->slot == which;
    if (bt->output != which)
        leave(bt);
    else
        bt->pairing = bt->passkey = false;
    bt->output = (uint8_t)which;
    bt->last_slot = (uint8_t)which;
    if (same_up)
        return;
    bt->connected = false;
    if (!bt->present) {
        bt->need_route = true; /* sent once present (start-up step 7) */
        return;
    }
    if (slot_paired(bt, which)) {
        cmd_reconnect(bt, which);
        bt->reconnect_at = now + RECONNECT_MS;
    } else {
        cmd_disconnect(bt);
    }
}

int ik_bt_pair(ik_bt *bt, unsigned n, uint64_t now)
{
    if (n == 0)
        n = bt->last_slot ? bt->last_slot : 1u;
    if (n > 4)
        return -1;
    if (!bt->vbus && bt->batt_cv && bt->batt_cv <= 410)
        return -1; /* very low battery: refused, as stock */
    leave(bt);
    bt->output = (uint8_t)n;
    bt->last_slot = (uint8_t)n;
    bt->connected = false;
    bt->pairing = true;
    bt->pair_until = now + PAIR_MS;
    if (!bt->present) {
        bt->need_route = true;
        return 0;
    }
    cmd_disconnect(bt);
    CMD(bt, 0, CMD_GAP_MS, 0x01, 0x02, (uint8_t)n);
    bt->slot = (uint8_t)n;
    return 0;
}

void ik_bt_unpair(ik_bt *bt, unsigned n)
{
    if (n == 0) {
        CMD(bt, 0, 0, 0x01, 0x05, 0x01);
    } else if (n <= 4) {
        CMD(bt, 0, 0, 0x01, 0x04, (uint8_t)n);
    }
    cmd_mask(bt);
}

void ik_bt_rssi_query(ik_bt *bt)
{
    bt->rssi_valid = false;
    CMD(bt, 0, CMD_GAP_MS, 0x00, 0x03);
}

void ik_bt_battery(ik_bt *bt, bool vbus, uint16_t cv)
{
    bt->vbus = vbus;
    if (cv)
        bt->batt_cv = cv;
}

/* ---------------------------------------------------------------------------------------------------- HID */

static bool in_bitmap(const uint8_t *nkro, unsigned len, unsigned u)
{
    unsigned byte = 1u + u / 8u;
    return byte < len && ((nkro[byte] >> (u % 8u)) & 1u);
}

bool ik_bt_keyboard(ik_bt *bt, const uint8_t *nkro, unsigned len, uint64_t now)
{
    /* press order: drop released usages, append new ones */
    unsigned k = 0;
    for (unsigned i = 0; i < bt->nheld; i++)
        if (in_bitmap(nkro, len, bt->held[i]))
            bt->held[k++] = bt->held[i];
    bt->nheld = k;
    for (unsigned u = 4; u < (len - 1u) * 8u && u < 0xE0u; u++) {
        if (!in_bitmap(nkro, len, u))
            continue;
        bool known = false;
        for (unsigned i = 0; i < bt->nheld && !known; i++)
            known = bt->held[i] == u;
        if (!known && bt->nheld < BT_HELD_MAX)
            bt->held[bt->nheld++] = (uint8_t)u;
    }
    uint8_t r[8] = {nkro[0], 0};
    for (unsigned i = 0; i < 6 && i < bt->nheld; i++)
        r[2 + i] = bt->held[i];
    if (!ik_bt_ready(bt))
        return true; /* dropped, never queued */
    if (!bt->kbd_owed && !memcmp(r, bt->kbd_sent, 8))
        return true;
    if (now - bt->kbd_at < HID_GAP_MS && bt->kbd_at)
        return false;
    if (send_frame(0x01, r, 8))
        return false;
    memcpy(bt->kbd_sent, r, 8);
    bt->kbd_owed = false;
    bt->kbd_at = now;
    return true;
}

static int8_t take(int32_t *acc)
{
    int32_t v = *acc > 127 ? 127 : *acc < -127 ? -127 : *acc;
    *acc -= v;
    return (int8_t)v;
}

void ik_bt_mouse(ik_bt *bt, uint8_t buttons, int32_t dx, int32_t dy, int32_t wheel, int32_t pan, uint64_t now)
{
    if (!ik_bt_ready(bt)) {
        bt->acc_x = bt->acc_y = bt->acc_w = bt->acc_p = 0;
        return;
    }
    bt->acc_x += dx, bt->acc_y += dy, bt->acc_w += wheel, bt->acc_p += pan;
    bool change = buttons != bt->buttons_sent;
    bool motion = bt->acc_x || bt->acc_y || bt->acc_w || bt->acc_p;
    if (!change && !(motion && now - bt->mouse_at >= MOUSE_MS))
        return;
    int32_t sx = bt->acc_x, sy = bt->acc_y, sw = bt->acc_w, sp = bt->acc_p;
    uint8_t m[5] = {buttons, (uint8_t)take(&bt->acc_x), (uint8_t)take(&bt->acc_y), (uint8_t)take(&bt->acc_w),
                    (uint8_t)take(&bt->acc_p)};
    if (send_frame(0x02, m, 5)) {
        bt->acc_x = sx, bt->acc_y = sy, bt->acc_w = sw, bt->acc_p = sp;
        return;
    }
    bt->buttons_sent = buttons;
    bt->mouse_at = now;
}

static void usage_frame(ik_bt *bt, uint8_t type, uint16_t u, uint16_t *sent)
{
    if (!ik_bt_ready(bt) || u == *sent)
        return;
    const uint8_t p[2] = {(uint8_t)u, (uint8_t)(u >> 8)};
    if (send_frame(type, p, 2) == 0)
        *sent = u;
}

void ik_bt_consumer(ik_bt *bt, uint16_t usage) { usage_frame(bt, 0x03, usage, &bt->consumer_sent); }
void ik_bt_system(ik_bt *bt, uint16_t usage) { usage_frame(bt, 0x06, usage, &bt->system_sent); }

void ik_bt_release_all(ik_bt *bt)
{
    static const uint8_t zero[8];
    if (ik_bt_ready(bt)) {
        if (memcmp(bt->kbd_sent, zero, 8))
            (void)send_frame(0x01, zero, 8);
        if (bt->buttons_sent)
            (void)send_frame(0x02, zero, 5);
        if (bt->consumer_sent)
            (void)send_frame(0x03, zero, 2);
        if (bt->system_sent)
            (void)send_frame(0x06, zero, 2);
    }
    memset(bt->kbd_sent, 0, sizeof bt->kbd_sent);
    bt->nheld = 0;
    bt->buttons_sent = 0;
    bt->consumer_sent = bt->system_sent = 0;
    bt->acc_x = bt->acc_y = bt->acc_w = bt->acc_p = 0;
}

void ik_bt_passkey_key(ik_bt *bt, uint16_t usage, uint64_t now)
{
    bool digit = (usage >= 0x1E && usage <= 0x27) || (usage >= 0x59 && usage <= 0x62);
    if (!(digit || usage == 0x2A || usage == 0x4C))
        return;
    bt->passkey_last = now;
    CMD(bt, 0, CMD_GAP_MS, 0x05, (uint8_t)usage);
}

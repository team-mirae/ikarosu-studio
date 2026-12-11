#include "tide.h"

#include <string.h>

#include "crypto.h"

#define CMD_TIDE 0xF1u
enum { SUB_HELLO = 0x01, SUB_AUTH = 0x02, SUB_STATE = 0x03, SUB_EVENT = 0x10, SUB_PAIR = 0x20, SUB_UNPAIR_ALL = 0x21,
       SUB_UNPAIR_ONE = 0x22 };

static struct {
    uint8_t key[TIDE_SLOTS][32];
    bool used[TIDE_SLOTS];

    bool challenge; /* a hello is waiting for its one auth / unpair-one try */
    uint8_t nk[16], nh[16];

    bool session;
    uint64_t lease_until;
    uint8_t kmac[32], kenc[32];
    uint32_t ctr_last;
    uint32_t seq;
    uint8_t take;

    uint64_t blocked_until; /* backstop */

    struct {
        uint8_t usage, edge, mods, flags;
        uint32_t time;
    } ev[TIDE_EVENTS];
    unsigned ev_head, ev_n;
} t;

static const uint8_t take_usage[7] = {0x35, 0x8B, 0x8A, 0x88, 0x91, 0x90, 0x39};

static void put_le16(uint8_t *p, uint16_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8); }
static void put_le32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24); }
static uint32_t get_le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

static void end_session(void)
{
    t.session = false;
    t.take = 0;
    t.ev_n = 0;
    memset(t.kmac, 0, sizeof t.kmac);
    memset(t.kenc, 0, sizeof t.kenc);
}

void tide_init(void)
{
    memset(&t, 0, sizeof t);
}

static bool blocked(void) { return tide_port_refused() || tide_port_now_ms() < t.blocked_until; }

void tide_poll(void)
{
    if (t.session && (tide_port_now_ms() >= t.lease_until || tide_port_refused()))
        end_session();
}

bool tide_session_active(void)
{
    tide_poll();
    return t.session;
}

static uint16_t remaining_ms(void)
{
    uint64_t now = tide_port_now_ms();
    return t.lease_until > now ? (uint16_t)(t.lease_until - now) : 0;
}

/* reply: 55 55 F1 <status> <sub> <len> <data> */
static bool reply(uint8_t r[TIDE_REPORT], uint8_t status, uint8_t sub, const uint8_t *data, uint8_t len)
{
    memset(r, 0, TIDE_REPORT);
    r[0] = 0x55, r[1] = 0x55, r[2] = CMD_TIDE, r[3] = status, r[4] = sub, r[5] = len;
    if (len)
        memcpy(r + 6, data, len);
    return true;
}

static void nonce(uint8_t n[12], char kind, uint32_t v)
{
    memset(n, 0, 12);
    n[0] = (uint8_t)kind;
    put_le32(n + 4, v);
}

static bool tag_ok(const uint8_t *key, const char *label, unsigned label_len, const uint8_t *tag)
{
    uint8_t mac[32];
    ik_hmac_sha256(key, 32, label, label_len, t.nk, 16, t.nh, 16, 0, 0, mac);
    bool ok = ik_ct_compare(mac, tag, 16) == 0;
    memset(mac, 0, sizeof mac);
    return ok;
}

static bool do_hello(const uint8_t *d, uint8_t r[TIDE_REPORT])
{
    uint8_t out[25];
    out[0] = TIDE_MAJOR, out[1] = TIDE_MINOR, out[2] = TIDE_FEATURES;
    put_le16(out + 3, TIDE_LEASE_MS);
    if (blocked())
        return reply(r, TIDE_BLOCKED, SUB_HELLO, out, 5);
    if (d[0] != TIDE_MAJOR)
        return reply(r, TIDE_UNSUPPORTED, SUB_HELLO, out, 5);
    uint8_t nk[16];
    if (tide_port_random(nk, 16) != 0)
        return reply(r, TIDE_UNSUPPORTED, SUB_HELLO, out, 5);
    memcpy(t.nk, nk, 16);
    memcpy(t.nh, d + 2, 16);
    t.challenge = true; /* replaces any pending challenge; a running session goes on */
    memcpy(out + 5, t.nk, 16);
    memcpy(out + 21, t.nh, 4);
    return reply(r, TIDE_OK, SUB_HELLO, out, 25);
}

static bool do_auth(const uint8_t *d, uint8_t r[TIDE_REPORT])
{
    if (blocked()) {
        end_session();
        return reply(r, TIDE_BLOCKED, SUB_AUTH, 0, 0);
    }
    if (!t.challenge)
        return reply(r, TIDE_NO_SESSION, SUB_AUTH, 0, 0);
    t.challenge = false; /* one try per challenge */
    uint8_t slot = d[0];
    if (slot >= TIDE_SLOTS || !t.used[slot] || !tag_ok(t.key[slot], "tide-auth", 9, d + 1))
        return reply(r, TIDE_AUTH_FAILED, SUB_AUTH, 0, 0);
    end_session();
    ik_hmac_sha256(t.key[slot], 32, "tide-mac", 8, t.nk, 16, t.nh, 16, 0, 0, t.kmac);
    ik_hmac_sha256(t.key[slot], 32, "tide-enc", 8, t.nk, 16, t.nh, 16, 0, 0, t.kenc);
    t.session = true;
    t.ctr_last = 0;
    t.seq = 0;
    t.ev_n = 0;
    t.lease_until = tide_port_now_ms() + TIDE_LEASE_MS;
    uint8_t out[2];
    put_le16(out, remaining_ms());
    return reply(r, TIDE_OK, SUB_AUTH, out, 2);
}

static bool do_state(const uint8_t *d, uint8_t r[TIDE_REPORT])
{
    if (blocked()) {
        end_session();
        return reply(r, TIDE_BLOCKED, SUB_STATE, 0, 0);
    }
    tide_poll();
    if (!t.session)
        return reply(r, TIDE_NO_SESSION, SUB_STATE, 0, 0);
    uint8_t msg[9], mac[32];
    msg[0] = SUB_STATE;
    memcpy(msg + 1, d, 8); /* ctr (4), mode, profile, caps, take */
    ik_hmac_sha256(t.kmac, 32, msg, 9, 0, 0, 0, 0, 0, 0, mac);
    uint32_t ctr = get_le32(d);
    if (ik_ct_compare(mac, d + 8, 12) != 0 || ctr <= t.ctr_last)
        return reply(r, TIDE_AUTH_FAILED, SUB_STATE, 0, 0);
    uint8_t mode = d[4], caps = d[6], take = d[7];
    if (mode > 1 || (caps & 0xFEu) || (take & 0x80u))
        return reply(r, TIDE_BAD_VALUE, SUB_STATE, 0, 0);
    t.ctr_last = ctr;
    t.take = take;
    t.lease_until = tide_port_now_ms() + TIDE_LEASE_MS;
    uint8_t out[6], n[12];
    memcpy(out, d + 4, 4);
    put_le16(out + 4, remaining_ms());
    nonce(n, 'R', ctr);
    ik_chacha20_xor(t.kenc, n, 0, out, sizeof out);
    return reply(r, TIDE_OK, SUB_STATE, out, 6);
}

static bool do_pair(const uint8_t *d, uint8_t r[TIDE_REPORT])
{
    static const uint8_t zero[32];
    if (memcmp(d, zero, 32) == 0)
        return reply(r, TIDE_BAD_VALUE, SUB_PAIR, 0, 0);
    for (uint8_t s = 0; s < TIDE_SLOTS; s++)
        if (t.used[s] && ik_ct_compare(t.key[s], d, 32) == 0)
            return reply(r, TIDE_OK, SUB_PAIR, &s, 1);
    uint8_t s = 0;
    while (s < TIDE_SLOTS && t.used[s])
        s++;
    if (s == TIDE_SLOTS)
        return reply(r, TIDE_BAD_VALUE, SUB_PAIR, 0, 0);
    if (!tide_port_presence(SUB_PAIR))
        return reply(r, TIDE_PRESENCE, SUB_PAIR, 0, 0);
    memcpy(t.key[s], d, 32);
    t.used[s] = true;
    return reply(r, TIDE_OK, SUB_PAIR, &s, 1);
}

static bool do_unpair_all(uint8_t r[TIDE_REPORT])
{
    if (!tide_port_presence(SUB_UNPAIR_ALL))
        return reply(r, TIDE_PRESENCE, SUB_UNPAIR_ALL, 0, 0);
    memset(t.key, 0, sizeof t.key);
    memset(t.used, 0, sizeof t.used);
    end_session();
    return reply(r, TIDE_OK, SUB_UNPAIR_ALL, 0, 0);
}

static bool do_unpair_one(const uint8_t *d, uint8_t r[TIDE_REPORT])
{
    if (!t.challenge)
        return reply(r, TIDE_NO_SESSION, SUB_UNPAIR_ONE, 0, 0);
    t.challenge = false;
    uint8_t slot = d[0];
    if (slot >= TIDE_SLOTS || !t.used[slot] || !tag_ok(t.key[slot], "tide-unpair", 11, d + 1))
        return reply(r, TIDE_AUTH_FAILED, SUB_UNPAIR_ONE, 0, 0);
    memset(t.key[slot], 0, 32);
    t.used[slot] = false;
    end_session();
    return reply(r, TIDE_OK, SUB_UNPAIR_ONE, 0, 0);
}

bool tide_request(const uint8_t q[TIDE_REPORT], uint8_t r[TIDE_REPORT])
{
    if (q[0] != 0xAA || q[1] != 0xAA)
        return false; /* not a framed request */
    if (q[2] != CMD_TIDE) {
        /* Any other command on this channel: the backstop. */
        end_session();
        t.blocked_until = tide_port_now_ms() + TIDE_BACKSTOP_MS;
        return false;
    }
    uint8_t sub = q[3], len = q[4];
    const uint8_t *d = q + 5;
    if (5u + len > TIDE_REPORT)
        return reply(r, TIDE_BAD_VALUE, sub, 0, 0);
    static const struct {
        uint8_t sub, len;
    } want[] = {{SUB_HELLO, 0x12}, {SUB_AUTH, 0x11}, {SUB_STATE, 0x14},
                {SUB_PAIR, 0x20},  {SUB_UNPAIR_ALL, 0x00}, {SUB_UNPAIR_ONE, 0x11}};
    bool known = false;
    for (unsigned i = 0; i < sizeof want / sizeof want[0]; i++)
        if (want[i].sub == sub)
            known = want[i].len == len;
    if (!known)
        return reply(r, TIDE_UNSUPPORTED, sub, 0, 0);
    if (tide_port_refused())
        end_session();
    switch (sub) {
    case SUB_HELLO:
        return do_hello(d, r);
    case SUB_AUTH:
        return do_auth(d, r);
    case SUB_STATE:
        return do_state(d, r);
    case SUB_PAIR:
        return do_pair(d, r);
    case SUB_UNPAIR_ALL:
        return do_unpair_all(r);
    default:
        return do_unpair_one(d, r);
    }
}

bool tide_takes(uint8_t usage)
{
    tide_poll();
    if (!t.session)
        return false;
    for (unsigned i = 0; i < 7; i++)
        if (take_usage[i] == usage)
            return (t.take >> i) & 1u;
    return false;
}

void tide_key_event(uint8_t usage, bool down, uint8_t mods)
{
    tide_poll();
    if (!t.session)
        return;
    bool ours = false;
    for (unsigned i = 0; i < 7; i++)
        ours |= take_usage[i] == usage;
    if (!ours)
        return;
    uint8_t flags = 0;
    if (t.ev_n == TIDE_EVENTS) { /* full: drop the oldest, mark the next one */
        t.ev_head = (t.ev_head + 1u) % TIDE_EVENTS;
        t.ev_n--;
        t.ev[t.ev_head].flags |= 1u;
    }
    unsigned i = (t.ev_head + t.ev_n) % TIDE_EVENTS;
    t.ev[i].usage = usage;
    t.ev[i].edge = down ? 1u : 0u;
    t.ev[i].mods = mods;
    t.ev[i].flags = flags;
    t.ev[i].time = (uint32_t)tide_port_now_ms();
    t.ev_n++;
}

bool tide_next_event(uint8_t out[TIDE_REPORT])
{
    tide_poll();
    if (!t.session || t.ev_n == 0)
        return false;
    uint8_t e[8], n[12];
    e[0] = t.ev[t.ev_head].usage;
    e[1] = t.ev[t.ev_head].edge;
    e[2] = t.ev[t.ev_head].mods;
    put_le32(e + 3, t.ev[t.ev_head].time);
    e[7] = t.ev[t.ev_head].flags;
    t.ev_head = (t.ev_head + 1u) % TIDE_EVENTS;
    t.ev_n--;
    nonce(n, 'E', t.seq);
    ik_chacha20_xor(t.kenc, n, 0, e, sizeof e);
    uint8_t data[12];
    put_le32(data, t.seq);
    memcpy(data + 4, e, 8);
    t.seq++;
    return reply(out, TIDE_OK, SUB_EVENT, data, 12);
}

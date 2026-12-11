/* Test vectors of docs/spec/firmup.md, against a simulated PFU updater. */
#include "../host/container.h"
#include "../host/firmup.h"
#include "../host/image.h"
#include "check.h"

#include <stdlib.h>

/* ---- simulated updater: implements the protocol as firmup.md describes it ---- */
typedef struct {
    unsigned char log[4096][64]; /* every request seen */
    size_t nlog;
    unsigned char pending[64];
    int have_reply;
    uint32_t size, received, sum;
    int ended, exited;
    unsigned char flash[160000];
    /* fault injection */
    int drop_reply_at;     /* request index whose reply is never sent, or -1 */
    int bad_count_at;      /* Send index answered with a wrong count, or -1 */
} sim_t;

static int sim_write(void *ctx, const uint8_t r[64])
{
    sim_t *s = ctx;
    if (s->nlog < 4096)
        memcpy(s->log[s->nlog], r, 64);
    size_t idx = s->nlog++;
    memset(s->pending, 0, 64);
    s->have_reply = 0;
    if (r[0] != 0xF7 || r[2] != (uint8_t)~r[1] || r[3] != 0)
        return 0; /* ignored */
    unsigned char *p = s->pending;
    switch (r[1]) {
    case 0x31:
        s->size = (uint32_t)r[8] << 16 | r[9] << 8 | r[10];
        s->received = 0;
        s->sum = 0;
        p[0] = 0xF6, p[1] = 0x41, p[2] = 0xBE, p[3] = 0;
        memcpy(p + 4, r + 4, 7);
        s->have_reply = 1;
        break;
    case 0x33: {
        uint32_t off = (uint32_t)r[4] << 16 | r[5] << 8 | r[6];
        size_t n = s->size - off < 56 ? s->size - off : 56;
        uint8_t sum = 0;
        for (size_t i = 0; i < n; i++)
            sum = (uint8_t)(sum + r[8 + i]);
        if (off != s->received || sum != r[7])
            return 0; /* no reply: host must time out */
        memcpy(s->flash + off, r + 8, n);
        for (size_t i = 0; i < n; i++)
            s->sum += r[8 + i];
        s->received += (uint32_t)n;
        uint32_t c = s->received + ((int)idx == s->bad_count_at ? 1 : 0);
        p[0] = 0xF6, p[1] = 0x42, p[2] = 0xBD, p[3] = 0;
        p[4] = (uint8_t)(c >> 16), p[5] = (uint8_t)(c >> 8), p[6] = (uint8_t)c, p[7] = r[7];
        p[20] = 0x77; /* later bytes are ignored by the host */
        s->have_reply = 1;
        break;
    }
    case 0x34:
        if (s->received != s->size || (uint8_t)s->sum != r[4])
            return 0;
        p[0] = 0xF6, p[1] = 0x44, p[2] = 0xBB, p[3] = 0, p[4] = r[4];
        s->ended = 1;
        s->have_reply = 1;
        break;
    case 0x63:
        s->exited = 1;
        break;
    }
    if ((int)idx == s->drop_reply_at)
        s->have_reply = 0;
    return 0;
}

static int sim_read(void *ctx, uint8_t r[64], int timeout_ms)
{
    (void)timeout_ms;
    sim_t *s = ctx;
    if (!s->have_reply)
        return 0;
    memcpy(r, s->pending, 64);
    s->have_reply = 0;
    return 1;
}

static sim_t *sim_new(void)
{
    sim_t *s = calloc(1, sizeof *s);
    s->drop_reply_at = -1;
    s->bad_count_at = -1;
    return s;
}

static void vector1_mode_change(void)
{
    unsigned char r[32], want[32] = {0x0b, 0x02};
    ik_vendor_enter_updater(r);
    CHECK_MEM(r, want, 32);
    CHECK(ik_vendor_report_allowed(r, 32) == 0);
    r[1] = 0x01; /* 0B 01: ROM DFU, never */
    CHECK(ik_vendor_report_allowed(r, 32) != 0);
    r[1] = 0x02;
    CHECK(ik_vendor_report_allowed(r, 33) != 0);
}

static void vector2_synthetic(void)
{
    unsigned char payload[16], img[64], want[64];
    unhex("f0ff0020 09840008 fee7fee7 fee7fee7", payload);
    size_t len = unhex("f0ff0020 09840008 fee7fee7 fee7fee7 ffff11df 83040001 55464410 8c4ef108 0224 00000000", img);
    (void)payload;
    sim_t *s = sim_new();
    ik_hid_io io = {s, sim_write, sim_read};
    char err[256] = "";
    CHECK(ik_firmup_install(&io, img, len, NULL, NULL, err, sizeof err) == 0);
    if (err[0])
        fprintf(stderr, "  %s\n", err);
    CHECK_EQ_U(s->nlog, 4);

    memset(want, 0, 64);
    unhex("f7 31 ce 00 08 00 84 00 00 00 26", want);
    CHECK_MEM(s->log[0], want, 64);

    memset(want, 0, 64);
    unhex("f7 33 cc 00 00 00 00 96", want);
    memcpy(want + 8, img, 38);
    CHECK_MEM(s->log[1], want, 64);

    memset(want, 0, 64);
    unhex("f7 34 cb 00 96", want);
    CHECK_MEM(s->log[2], want, 64);

    memset(want, 0, 64);
    unhex("f7 63 9c 00", want);
    CHECK_MEM(s->log[3], want, 64);

    CHECK(s->ended && s->exited);
    CHECK_MEM(s->flash, img, len);

    /* expected reply prefixes */
    unsigned char p[16], e[16];
    size_t n = ik_rep_start(p, 38);
    CHECK_EQ_U(unhex("f6 41 be 00 08 00 84 00 00 00 26", e), n);
    CHECK_MEM(p, e, n);
    n = ik_rep_send(p, 0, 38, 0x96);
    CHECK_EQ_U(unhex("f6 42 bd 00 00 00 26 96", e), n);
    CHECK_MEM(p, e, n);
    n = ik_rep_end(p, 0x96);
    CHECK_EQ_U(unhex("f6 44 bb 00 96", e), n);
    CHECK_MEM(p, e, n);
    free(s);
}

/* Vectors 3 and 4: framing for the reference prober's and stock's lengths (content is synthetic). */
static void framing(size_t len, const char *start_hex, size_t packets, size_t last, uint32_t last_off)
{
    unsigned char *img = malloc(len), want[64];
    for (size_t i = 0; i < len; i++)
        img[i] = (unsigned char)(i * 7 + 3);
    sim_t *s = sim_new();
    ik_hid_io io = {s, sim_write, sim_read};
    char err[256] = "";
    CHECK(ik_firmup_install(&io, img, len, NULL, NULL, err, sizeof err) == 0);
    if (err[0])
        fprintf(stderr, "  %s\n", err);
    CHECK_EQ_U(s->nlog, packets + 3);
    memset(want, 0, 64);
    unhex(start_hex, want);
    CHECK_MEM(s->log[0], want, 64);
    const unsigned char *lastreq = s->log[packets];
    CHECK_EQ_U((uint32_t)lastreq[4] << 16 | lastreq[5] << 8 | lastreq[6], last_off);
    /* the last packet has `last` data bytes and zero padding */
    for (size_t i = 8 + last; i < 64; i++)
        CHECK(lastreq[i] == 0);
    CHECK_MEM(lastreq + 8, img + last_off, last);
    CHECK_MEM(s->flash, img, len);
    free(s);
    free(img);
}

static void vector6_generic(void)
{
    unsigned char r[64], want[64] = {0}, p[16], e[16];
    const unsigned char d[3] = {1, 2, 3};
    CHECK_EQ_U(ik_req_send(r, 0x38, d, 3), 11);
    unhex("f7 33 cc 00 00 00 38 06 01 02 03", want);
    CHECK_MEM(r, want, 64);
    size_t n = ik_rep_send(p, 0x38, 3, 0x06);
    unhex("f6 42 bd 00 00 00 3b 06", e);
    CHECK_MEM(p, e, n);
}

static void aborts(void)
{
    unsigned char img[200];
    for (size_t i = 0; i < sizeof img; i++)
        img[i] = (unsigned char)i;
    char err[256];

    sim_t *s = sim_new();
    ik_hid_io io = {s, sim_write, sim_read};
    s->drop_reply_at = 2; /* second Send gets no reply */
    CHECK(ik_firmup_install(&io, img, sizeof img, NULL, NULL, err, sizeof err) != 0);
    CHECK_EQ_U(s->nlog, 3); /* no retry, nothing after */
    CHECK(!s->exited);
    free(s);

    s = sim_new();
    io.ctx = s;
    s->bad_count_at = 1; /* right command, wrong count: a lost packet */
    CHECK(ik_firmup_install(&io, img, sizeof img, NULL, NULL, err, sizeof err) != 0);
    CHECK_EQ_U(s->nlog, 2);
    free(s);

    s = sim_new();
    io.ctx = s;
    s->drop_reply_at = 0; /* no answer to Start */
    CHECK(ik_firmup_install(&io, img, sizeof img, NULL, NULL, err, sizeof err) != 0);
    CHECK_EQ_U(s->nlog, 1);
    free(s);
}

static void guard(void)
{
    unsigned char r[64];
    ik_req_start(r, 100);
    CHECK(ik_firmup_request_allowed(r) == 0);
    r[6] = 0x80; /* Start address other than 08 00 84 00 */
    CHECK(ik_firmup_request_allowed(r) != 0);
    ik_req_end(r, 1);
    CHECK(ik_firmup_request_allowed(r) == 0);
    r[3] = 0x01; /* Bluetooth type */
    CHECK(ik_firmup_request_allowed(r) != 0);
    memset(r, 0, 64);
    r[0] = 0xF7, r[1] = 0x61, r[2] = 0x9E; /* relay */
    CHECK(ik_firmup_request_allowed(r) != 0);
    r[1] = 0x01, r[2] = 0xFE; /* version query: not sent by this tool */
    CHECK(ik_firmup_request_allowed(r) != 0);
    ik_req_exit(r);
    CHECK(ik_firmup_request_allowed(r) == 0);
    r[2] = 0; /* bad complement */
    CHECK(ik_firmup_request_allowed(r) != 0);
}

/* Synthetic container: header decoding of firmup.md vector 5, sums, tail. */
static size_t put_rec(unsigned char *b, const char *tag, uint16_t ver, const unsigned char *pl, uint32_t len)
{
    uint32_t s = 0;
    for (uint32_t i = 0; i < len; i++)
        s += pl[i];
    memcpy(b, tag, 4);
    b[4] = b[5] = 0;
    b[6] = s >> 24, b[7] = s >> 16, b[8] = s >> 8, b[9] = s;
    b[10] = ver >> 8, b[11] = ver;
    b[12] = len >> 24, b[13] = len >> 16, b[14] = len >> 8, b[15] = len;
    memcpy(b + 16, pl, len);
    size_t padded = (len + 15) & ~15u;
    memset(b + 16 + len, 0xff, padded - len);
    return 16 + padded;
}

static unsigned char *with_sum(uint32_t len, uint32_t sum)
{
    unsigned char *p = malloc(len);
    uint32_t base = sum / len, rem = sum % len;
    for (uint32_t i = 0; i < len; i++)
        p[i] = (unsigned char)(base + (i < rem));
    return p;
}

static void container(void)
{
    unsigned char *buf = calloc(1, 200000);
    unsigned char *main_pl = with_sum(93010, 0x0090B5E7), *bt = with_sum(74680, 0x0074a539);
    unsigned char tp[5] = {1, 2, 3, 4, 5};
    size_t off = 0;
    off += put_rec(buf + off, "MAIN", 0x0224, main_pl, 93010);
    size_t bt_off = off;
    off += put_rec(buf + off, "BT  ", 0x0201, bt, 74680);
    off += put_rec(buf + off, "TP1 ", 0x0001, tp, 5);
    off += put_rec(buf + off, "TP2 ", 0x0001, tp, 5);
    off += put_rec(buf + off, "TP3 ", 0x0001, tp, 5);
    off += put_rec(buf + off, "TP4 ", 0x4200, tp, 5);
    memcpy(buf + off, "PD-ID120B", 9);
    memcpy(buf + off + 16, "B209", 4);
    size_t len = off + 32;

    unsigned char h[16];
    unhex("4d41494e 0000 0090b5e7 0224 00016b52", h);
    CHECK_MEM(buf, h, 16);
    unhex("42542020 0000 0074a539 0201 000123b8", h);
    CHECK_MEM(buf + bt_off, h, 16);

    ik_container c;
    char err[256];
    CHECK(ik_container_parse(buf, len, &c, err, sizeof err) == 0);
    CHECK_EQ_U(c.rec[0].len, 93010);
    CHECK_EQ_U(c.rec[0].sum32, 0x0090B5E7);
    CHECK_EQ_U(c.rec[0].version, 0x0224);
    CHECK_EQ_U(c.rec[0].offset, 16);
    CHECK_EQ_U(c.rec[1].len, 74680);
    CHECK_STR(c.rec[5].tag, "TP4 ");
    CHECK_STR(c.model, "PD-ID120B");
    CHECK_STR(c.fwversion, "B209");
    CHECK_EQ_U(c.records_end, off);

    buf[100] ^= 1; /* MAIN sum mismatch */
    CHECK(ik_container_parse(buf, len, &c, err, sizeof err) != 0);
    buf[100] ^= 1;
    CHECK(ik_container_parse(buf, len - 1, &c, err, sizeof err) != 0); /* short tail */
    buf[bt_off] = 'X';
    CHECK(ik_container_parse(buf, len, &c, err, sizeof err) != 0);
    free(buf);
    free(main_pl);
    free(bt);
}

int main(void)
{
    vector1_mode_change();
    vector2_synthetic();
    framing(85918, "f7 31 ce 00 08 00 84 00 01 4f 9e", 1535, 14, 0x014f90);
    framing(93010, "f7 31 ce 00 08 00 84 00 01 6b 52", 1661, 50, 1660 * 56);
    vector6_generic();
    aborts();
    guard();
    container();
    TEST_DONE("test_firmup");
}

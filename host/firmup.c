#include "firmup.h"
#include "image.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#define CMD_START 0x31
#define CMD_SEND 0x33
#define CMD_END 0x34
#define CMD_EXIT 0x63
#define TYPE_MCU 0x00

static int fail(char *err, size_t errlen, const char *fmt, ...)
{
    if (err && errlen) {
        va_list ap;
        va_start(ap, fmt);
        vsnprintf(err, errlen, fmt, ap);
        va_end(ap);
    }
    return -1;
}

static void hdr(uint8_t *r, uint8_t lead, uint8_t cmd)
{
    r[0] = lead;
    r[1] = cmd;
    r[2] = (uint8_t)~cmd;
    r[3] = TYPE_MCU;
}

static void be24(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 16);
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)v;
}

static const uint8_t start_addr[4] = {0x08, 0x00, 0x84, 0x00};

size_t ik_req_start(uint8_t r[IK_REPORT_LEN], uint32_t size)
{
    memset(r, 0, IK_REPORT_LEN);
    hdr(r, 0xF7, CMD_START);
    memcpy(r + 4, start_addr, 4);
    be24(r + 8, size);
    return 11;
}

size_t ik_req_send(uint8_t r[IK_REPORT_LEN], uint32_t offset, const uint8_t *data, size_t n)
{
    uint8_t s = 0;
    memset(r, 0, IK_REPORT_LEN);
    hdr(r, 0xF7, CMD_SEND);
    be24(r + 4, offset);
    for (size_t i = 0; i < n; i++)
        s = (uint8_t)(s + data[i]);
    r[7] = s;
    memcpy(r + 8, data, n);
    return 8 + n;
}

size_t ik_req_end(uint8_t r[IK_REPORT_LEN], uint8_t sum8)
{
    memset(r, 0, IK_REPORT_LEN);
    hdr(r, 0xF7, CMD_END);
    r[4] = sum8;
    return 5;
}

size_t ik_req_exit(uint8_t r[IK_REPORT_LEN])
{
    memset(r, 0, IK_REPORT_LEN);
    hdr(r, 0xF7, CMD_EXIT);
    return 4;
}

size_t ik_rep_start(uint8_t p[16], uint32_t size)
{
    hdr(p, 0xF6, 0x41);
    memcpy(p + 4, start_addr, 4);
    be24(p + 8, size);
    return 11;
}

size_t ik_rep_send(uint8_t p[16], uint32_t offset, size_t n, uint8_t sum8)
{
    hdr(p, 0xF6, 0x42);
    be24(p + 4, offset + (uint32_t)n);
    p[7] = sum8;
    return 8;
}

size_t ik_rep_end(uint8_t p[16], uint8_t sum8)
{
    hdr(p, 0xF6, 0x44);
    p[4] = sum8;
    return 5;
}

int ik_firmup_request_allowed(const uint8_t r[IK_REPORT_LEN])
{
    if (r[0] != 0xF7 || r[2] != (uint8_t)~r[1] || r[3] != TYPE_MCU)
        return -1;
    switch (r[1]) {
    case CMD_START:
        return memcmp(r + 4, start_addr, 4) == 0 ? 0 : -1;
    case CMD_SEND:
    case CMD_END:
    case CMD_EXIT:
        return 0;
    default:
        return -1;
    }
}

void ik_vendor_enter_updater(uint8_t r[IK_VENDOR_REPORT_LEN])
{
    memset(r, 0, IK_VENDOR_REPORT_LEN);
    r[0] = 0x0B;
    r[1] = 0x02;
}

int ik_vendor_report_allowed(const uint8_t *r, size_t len)
{
    uint8_t want[IK_VENDOR_REPORT_LEN];
    ik_vendor_enter_updater(want);
    return len == IK_VENDOR_REPORT_LEN && memcmp(r, want, len) == 0 ? 0 : -1;
}

static int xchg(const ik_hid_io *io, const uint8_t req[IK_REPORT_LEN], const uint8_t *want, size_t wlen,
                const char *what, char *err, size_t errlen)
{
    uint8_t rep[IK_REPORT_LEN];
    if (ik_firmup_request_allowed(req))
        return fail(err, errlen, "%s: refusing to send a request outside the allowed set", what);
    if (io->write(io->ctx, req))
        return fail(err, errlen, "%s: write failed", what);
    if (!want)
        return 0;
    int got = io->read(io->ctx, rep, IK_REPLY_TIMEOUT_MS);
    if (got < 0)
        return fail(err, errlen, "%s: read failed", what);
    if (got == 0)
        return fail(err, errlen, "%s: no reply within %d ms", what, IK_REPLY_TIMEOUT_MS);
    if (memcmp(rep, want, wlen) != 0) {
        char hex[3 * 16 + 1] = {0};
        for (size_t i = 0; i < wlen && i < 16; i++)
            snprintf(hex + 3 * i, 4, "%02x ", rep[i]);
        return fail(err, errlen, "%s: unexpected reply %s", what, hex);
    }
    return 0;
}

int ik_firmup_install(const ik_hid_io *io, const uint8_t *img, size_t len, ik_progress_fn progress, void *pctx,
                      char *err, size_t errlen)
{
    uint8_t req[IK_REPORT_LEN], want[16];
    char what[48];
    if (len == 0 || len > IK_IMG_MAX_LEN)
        return fail(err, errlen, "image length %zu out of range", len);

    ik_req_start(req, (uint32_t)len);
    size_t wl = ik_rep_start(want, (uint32_t)len);
    if (xchg(io, req, want, wl, "Start", err, errlen))
        return -1;

    uint32_t total = 0;
    for (size_t off = 0; off < len; off += IK_PACKET_DATA) {
        size_t n = len - off < IK_PACKET_DATA ? len - off : IK_PACKET_DATA;
        ik_req_send(req, (uint32_t)off, img + off, n);
        wl = ik_rep_send(want, (uint32_t)off, n, req[7]);
        snprintf(what, sizeof what, "Send at offset 0x%06zx", off);
        if (xchg(io, req, want, wl, what, err, errlen))
            return -1;
        if (progress)
            progress(pctx, off + n, len);
    }
    for (size_t i = 0; i < len; i++)
        total += img[i];

    ik_req_end(req, (uint8_t)total);
    wl = ik_rep_end(want, (uint8_t)total);
    if (xchg(io, req, want, wl, "End", err, errlen))
        return -1;

    ik_req_exit(req);
    return xchg(io, req, NULL, 0, "Exit", err, errlen);
}

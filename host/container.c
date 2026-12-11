#include "container.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

static const char *const tags[IK_CONTAINER_RECORDS] = {"MAIN", "BT  ", "TP1 ", "TP2 ", "TP3 ", "TP4 "};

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

static uint32_t be32(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }

/* Copies a NUL-padded 16-byte field; refuses non-printable bytes before the padding. */
static int str16(const uint8_t *p, char out[17])
{
    size_t n = 0;
    while (n < 16 && p[n])
        n++;
    for (size_t i = 0; i < n; i++)
        if (p[i] < 0x20 || p[i] > 0x7e)
            return -1;
    for (size_t i = n; i < 16; i++)
        if (p[i])
            return -1;
    memcpy(out, p, n);
    out[n] = 0;
    return 0;
}

int ik_container_parse(const uint8_t *buf, size_t len, ik_container *c, char *err, size_t errlen)
{
    memset(c, 0, sizeof *c);
    size_t off = 0;
    for (int i = 0; i < IK_CONTAINER_RECORDS; i++) {
        if (len - off < 16 || off > len)
            return fail(err, errlen, "record %d header runs past the end", i);
        const uint8_t *h = buf + off;
        if (memcmp(h, tags[i], 4) != 0)
            return fail(err, errlen, "record %d: tag is not \"%s\"", i, tags[i]);
        if (h[4] || h[5])
            return fail(err, errlen, "record %s: header bytes 4-5 are not zero", tags[i]);
        ik_record *r = &c->rec[i];
        memcpy(r->tag, h, 4);
        r->sum32 = be32(h + 6);
        r->version = (uint16_t)(h[10] << 8 | h[11]);
        r->len = be32(h + 12);
        r->offset = off + 16;
        size_t padded = ((size_t)r->len + 15u) & ~(size_t)15u;
        if (padded > len - r->offset)
            return fail(err, errlen, "record %s: payload of %u bytes runs past the end", tags[i], r->len);
        uint32_t s = 0;
        for (size_t k = 0; k < r->len; k++)
            s += buf[r->offset + k];
        if (s != r->sum32)
            return fail(err, errlen, "record %s: payload sum 0x%08x, header says 0x%08x", tags[i], s, r->sum32);
        off = r->offset + padded;
    }
    c->records_end = off;
    if (len - off != 32)
        return fail(err, errlen, "expected a 32-byte tail after the records, found %zu bytes", len - off);
    if (str16(buf + off, c->model) || str16(buf + off + 16, c->fwversion))
        return fail(err, errlen, "tail strings are not NUL-padded ASCII");
    return 0;
}

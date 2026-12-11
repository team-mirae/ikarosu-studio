#include "image.h"
#include "../common/crc32.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* bcdDevice 0xFFFF, idProduct 0xDF11, idVendor 0x0483, bcdDFU 0x0100, "UFD", length 16 (image.md). */
const uint8_t ik_trailer_head[12] = {0xff, 0xff, 0x11, 0xdf, 0x83, 0x04, 0x00, 0x01, 0x55, 0x46, 0x44, 0x10};
static const uint8_t trailer_build[2] = {0x02, 0x24}; /* decided in image.md */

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

static uint32_t rd32(const uint8_t *p)
{
    return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

int ik_check_vectors(const uint8_t *payload, size_t plen, char *err, size_t errlen)
{
    if (plen < 8)
        return fail(err, errlen, "payload of %zu bytes has no vector table", plen);
    uint32_t sp = rd32(payload), rv = rd32(payload + 4);
    if ((sp & 3u) != 0 || sp <= IK_SP_LOW || sp > IK_SP_HIGH)
        return fail(err, errlen, "initial SP 0x%08x outside (0x%08x, 0x%08x] or not 4-byte aligned", sp, IK_SP_LOW,
                    IK_SP_HIGH);
    if ((rv & 1u) == 0)
        return fail(err, errlen, "reset vector 0x%08x is even (no Thumb bit)", rv);
    uint32_t target = rv - 1u;
    if (target < IK_IMG_BASE || (uint64_t)target >= (uint64_t)IK_IMG_BASE + plen)
        return fail(err, errlen, "reset vector 0x%08x points outside the payload 0x%08x-0x%08zx", rv, IK_IMG_BASE,
                    (size_t)IK_IMG_BASE + plen - 1);
    return 0;
}

uint32_t ik_dfu_crc(const uint8_t *img, size_t len)
{
    return ik_crc32_update(IK_CRC32_INIT, img, len - 10u);
}

int ik_pack(const uint8_t *payload, size_t plen, uint8_t **out, size_t *outlen, char *err, size_t errlen)
{
    size_t padded = (plen + 3u) & ~(size_t)3u;
    size_t total = padded + IK_TRAILER_LEN;
    if (ik_check_vectors(payload, plen, err, errlen))
        return -1;
    if (total > IK_IMG_MAX_LEN)
        return fail(err, errlen, "image of %zu bytes exceeds the %u-byte limit", total, IK_IMG_MAX_LEN);
    uint8_t *img = malloc(total);
    if (!img)
        return fail(err, errlen, "out of memory");
    memcpy(img, payload, plen);
    memset(img + plen, 0xFF, padded - plen);
    uint8_t *t = img + padded;
    memcpy(t, ik_trailer_head, 12);
    uint32_t crc = ik_crc32_update(IK_CRC32_INIT, img, padded + 12u);
    t[12] = (uint8_t)crc;
    t[13] = (uint8_t)(crc >> 8);
    t[14] = (uint8_t)(crc >> 16);
    t[15] = (uint8_t)(crc >> 24);
    memcpy(t + 16, trailer_build, 2);
    memset(t + 18, 0, 4);
    *out = img;
    *outlen = total;
    return 0;
}

int ik_image_check(const uint8_t *img, size_t len, char *err, size_t errlen)
{
    if (len < IK_TRAILER_LEN + 8u)
        return fail(err, errlen, "image of %zu bytes is too short", len);
    if (len > IK_IMG_MAX_LEN)
        return fail(err, errlen, "image of %zu bytes exceeds the %u-byte limit", len, IK_IMG_MAX_LEN);
    size_t plen = len - IK_TRAILER_LEN;
    if (ik_check_vectors(img, plen, err, errlen))
        return -1;
    const uint8_t *t = img + plen;
    if (memcmp(t, ik_trailer_head, 12) != 0)
        return fail(err, errlen, "trailer head is not the DFU suffix ff ff 11 df 83 04 00 01 55 46 44 10");
    uint32_t want = rd32(t + 12), got = ik_dfu_crc(img, len);
    if (want != got)
        return fail(err, errlen, "trailer CRC 0x%08x does not match computed 0x%08x", want, got);
    return 0;
}

void ik_image_stats_of(const uint8_t *img, size_t len, ik_image_stats *st)
{
    uint32_t s = 0;
    for (size_t i = 0; i < len; i++)
        s += img[i];
    st->len = len;
    st->sum8 = (uint8_t)s;
    st->sum32 = s;
    st->packets = (len + IK_PACKET_DATA - 1u) / IK_PACKET_DATA;
    st->last_packet = len == 0 ? 0 : len - (st->packets - 1u) * IK_PACKET_DATA;
}

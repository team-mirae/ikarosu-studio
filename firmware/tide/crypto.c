#include "crypto.h"

#include <string.h>

static uint32_t rotr(uint32_t x, unsigned n) { return (x >> n) | (x << (32u - n)); }
static uint32_t rotl(uint32_t x, unsigned n) { return (x << n) | (x >> (32u - n)); }

static const uint32_t K256[64] = {
    0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1, 0x923f82a4, 0xab1c5ed5,
    0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe, 0x9bdc06a7, 0xc19bf174,
    0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa, 0x5cb0a9dc, 0x76f988da,
    0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147, 0x06ca6351, 0x14292967,
    0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb, 0x81c2c92e, 0x92722c85,
    0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624, 0xf40e3585, 0x106aa070,
    0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a, 0x5b9cca4f, 0x682e6ff3,
    0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb, 0xbef9a3f7, 0xc67178f2,
};

static void sha256_block(uint32_t h[8], const uint8_t b[64])
{
    uint32_t w[64], a[8];
    for (unsigned i = 0; i < 16; i++)
        w[i] = (uint32_t)b[4 * i] << 24 | (uint32_t)b[4 * i + 1] << 16 | (uint32_t)b[4 * i + 2] << 8 | b[4 * i + 3];
    for (unsigned i = 16; i < 64; i++) {
        uint32_t s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
        uint32_t s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
        w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }
    memcpy(a, h, sizeof a);
    for (unsigned i = 0; i < 64; i++) {
        uint32_t S1 = rotr(a[4], 6) ^ rotr(a[4], 11) ^ rotr(a[4], 25);
        uint32_t ch = (a[4] & a[5]) ^ (~a[4] & a[6]);
        uint32_t t1 = a[7] + S1 + ch + K256[i] + w[i];
        uint32_t S0 = rotr(a[0], 2) ^ rotr(a[0], 13) ^ rotr(a[0], 22);
        uint32_t maj = (a[0] & a[1]) ^ (a[0] & a[2]) ^ (a[1] & a[2]);
        uint32_t t2 = S0 + maj;
        a[7] = a[6], a[6] = a[5], a[5] = a[4], a[4] = a[3] + t1;
        a[3] = a[2], a[2] = a[1], a[1] = a[0], a[0] = t1 + t2;
    }
    for (unsigned i = 0; i < 8; i++)
        h[i] += a[i];
}

void ik_sha256_init(ik_sha256 *s)
{
    static const uint32_t iv[8] = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a,
                                   0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
    memcpy(s->h, iv, sizeof iv);
    s->len = 0;
    s->n = 0;
}

void ik_sha256_update(ik_sha256 *s, const void *data, size_t len)
{
    const uint8_t *p = data;
    s->len += len;
    while (len) {
        size_t k = 64 - s->n < len ? 64 - s->n : len;
        memcpy(s->buf + s->n, p, k);
        s->n += k, p += k, len -= k;
        if (s->n == 64) {
            sha256_block(s->h, s->buf);
            s->n = 0;
        }
    }
}

void ik_sha256_final(ik_sha256 *s, uint8_t out[32])
{
    uint64_t bits = s->len * 8u;
    uint8_t pad = 0x80, zero = 0, lenb[8];
    ik_sha256_update(s, &pad, 1);
    while (s->n != 56)
        ik_sha256_update(s, &zero, 1);
    for (unsigned i = 0; i < 8; i++)
        lenb[i] = (uint8_t)(bits >> (56 - 8 * i));
    ik_sha256_update(s, lenb, 8);
    for (unsigned i = 0; i < 8; i++) {
        out[4 * i] = (uint8_t)(s->h[i] >> 24);
        out[4 * i + 1] = (uint8_t)(s->h[i] >> 16);
        out[4 * i + 2] = (uint8_t)(s->h[i] >> 8);
        out[4 * i + 3] = (uint8_t)s->h[i];
    }
}

void ik_hmac_sha256(const uint8_t *key, size_t keylen, const void *p1, size_t n1, const void *p2, size_t n2,
                    const void *p3, size_t n3, const void *p4, size_t n4, uint8_t out[32])
{
    uint8_t k[64], pad[64], inner[32];
    ik_sha256 s;
    memset(k, 0, sizeof k);
    if (keylen > 64) {
        ik_sha256_init(&s);
        ik_sha256_update(&s, key, keylen);
        ik_sha256_final(&s, k);
    } else {
        memcpy(k, key, keylen);
    }
    for (unsigned i = 0; i < 64; i++)
        pad[i] = k[i] ^ 0x36;
    ik_sha256_init(&s);
    ik_sha256_update(&s, pad, 64);
    if (n1) ik_sha256_update(&s, p1, n1);
    if (n2) ik_sha256_update(&s, p2, n2);
    if (n3) ik_sha256_update(&s, p3, n3);
    if (n4) ik_sha256_update(&s, p4, n4);
    ik_sha256_final(&s, inner);
    for (unsigned i = 0; i < 64; i++)
        pad[i] = k[i] ^ 0x5c;
    ik_sha256_init(&s);
    ik_sha256_update(&s, pad, 64);
    ik_sha256_update(&s, inner, 32);
    ik_sha256_final(&s, out);
    memset(k, 0, sizeof k);
    memset(pad, 0, sizeof pad);
}

#define QR(a, b, c, d)                                                                                             \
    a += b, d ^= a, d = rotl(d, 16), c += d, b ^= c, b = rotl(b, 12), a += b, d ^= a, d = rotl(d, 8), c += d,      \
        b ^= c, b = rotl(b, 7)

static uint32_t le32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

void ik_chacha20_xor(const uint8_t key[32], const uint8_t nonce[12], uint32_t counter, uint8_t *data, size_t len)
{
    uint32_t st[16], x[16];
    st[0] = 0x61707865, st[1] = 0x3320646e, st[2] = 0x79622d32, st[3] = 0x6b206574;
    for (unsigned i = 0; i < 8; i++)
        st[4 + i] = le32(key + 4 * i);
    st[12] = counter;
    for (unsigned i = 0; i < 3; i++)
        st[13 + i] = le32(nonce + 4 * i);
    while (len) {
        memcpy(x, st, sizeof x);
        for (unsigned r = 0; r < 10; r++) {
            QR(x[0], x[4], x[8], x[12]);
            QR(x[1], x[5], x[9], x[13]);
            QR(x[2], x[6], x[10], x[14]);
            QR(x[3], x[7], x[11], x[15]);
            QR(x[0], x[5], x[10], x[15]);
            QR(x[1], x[6], x[11], x[12]);
            QR(x[2], x[7], x[8], x[13]);
            QR(x[3], x[4], x[9], x[14]);
        }
        for (unsigned i = 0; i < 16 && len; i++) {
            uint32_t v = x[i] + st[i];
            for (unsigned j = 0; j < 4 && len; j++, len--)
                *data++ ^= (uint8_t)(v >> (8 * j));
        }
        st[12]++;
    }
    memset(x, 0, sizeof x);
}

int ik_ct_compare(const uint8_t *a, const uint8_t *b, size_t n)
{
    uint8_t d = 0;
    for (size_t i = 0; i < n; i++)
        d |= (uint8_t)(a[i] ^ b[i]);
    return d;
}

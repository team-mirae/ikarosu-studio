/* SHA-256 (FIPS 180-4), HMAC-SHA-256 (RFC 2104) and ChaCha20 (RFC 8439) for bada-tide. Portable, no tables in RAM. */
#ifndef IK_CRYPTO_H
#define IK_CRYPTO_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t h[8];
    uint64_t len;
    uint8_t buf[64];
    size_t n;
} ik_sha256;

void ik_sha256_init(ik_sha256 *s);
void ik_sha256_update(ik_sha256 *s, const void *data, size_t len);
void ik_sha256_final(ik_sha256 *s, uint8_t out[32]);

/* HMAC-SHA-256 over the concatenation of up to four parts (NULL/0 parts are skipped). */
void ik_hmac_sha256(const uint8_t *key, size_t keylen, const void *p1, size_t n1, const void *p2, size_t n2,
                    const void *p3, size_t n3, const void *p4, size_t n4, uint8_t out[32]);

/* XORs data with the ChaCha20 keystream (block counter starting at `counter`). */
void ik_chacha20_xor(const uint8_t key[32], const uint8_t nonce[12], uint32_t counter, uint8_t *data, size_t len);

/* Constant-time comparison: 0 if equal. */
int ik_ct_compare(const uint8_t *a, const uint8_t *b, size_t n);

#endif

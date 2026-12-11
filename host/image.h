/* Application image format for PFU's updater: docs/spec/image.md. */
#ifndef IK_IMAGE_H
#define IK_IMAGE_H

#include <stddef.h>
#include <stdint.h>

#define IK_IMG_BASE        0x08008400u
#define IK_IMG_END         0x0802F000u                  /* first address an image may not reach */
#define IK_IMG_MAX_LEN     (IK_IMG_END - IK_IMG_BASE)   /* 158,720: limit on the whole image */
#define IK_TRAILER_LEN     22u
#define IK_PACKET_DATA     56u                          /* firmup.md: data bytes per Send */
#define IK_SP_LOW          0x20000000u                  /* SP must be strictly above */
#define IK_SP_HIGH         0x2000FFF0u                  /* and at most this (top 16 bytes reserved) */

typedef struct {
    size_t   len;          /* whole image, trailer included */
    uint8_t  sum8;         /* sum of all bytes mod 256 (FirmupEnd) */
    uint32_t sum32;        /* sum of all bytes mod 2^32 (app record word 0) */
    size_t   packets;      /* ceil(len / 56) */
    size_t   last_packet;  /* data bytes in the last packet */
} ik_image_stats;

/* Checks word 0 (SP) and word 1 (reset) of a payload of plen bytes. 0 = ok, else -1 and err filled. */
int ik_check_vectors(const uint8_t *payload, size_t plen, char *err, size_t errlen);

/* Pads payload with 0xFF to a multiple of 4, checks vectors, appends the trailer, checks the length.
 * On success *out is malloc'd (caller frees) and 0 is returned. */
int ik_pack(const uint8_t *payload, size_t plen, uint8_t **out, size_t *outlen, char *err, size_t errlen);

/* check mode: vector words, length limit, trailer head, CRC (bytes 18-21 ignored). */
int ik_image_check(const uint8_t *img, size_t len, char *err, size_t errlen);

void ik_image_stats_of(const uint8_t *img, size_t len, ik_image_stats *st);

/* DFU-suffix CRC (no final xor) over img[0 .. len-10), i.e. payload + trailer bytes 0-11. */
uint32_t ik_dfu_crc(const uint8_t *img, size_t len);

extern const uint8_t ik_trailer_head[12];

#endif

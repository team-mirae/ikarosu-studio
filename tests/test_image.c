/* Test vectors of docs/spec/image.md. Vectors 2 and 3 need files that are never committed:
 *   IK_TEST_PROBER_IMAGE=<reference prober image>  IK_TEST_PFU_CONTAINER=<PD-ID120_B209_JP.bin> */
#include "../common/crc32.h"
#include "../host/container.h"
#include "../host/image.h"
#include "../host/util.h"
#include "check.h"

#include <stdlib.h>

static void put32(unsigned char *p, unsigned v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }

static void crc_vectors(void)
{
    /* console.md: AT+DUMP=08000000,8 of PFU's updater vectors -> crc32=944234e1 */
    unsigned char b[8];
    unhex("e0910020a1010008", b);
    CHECK_EQ_U(ik_crc32(b, 8), 0x944234e1);
    /* console.md: 32 bytes of ff -> crc32=ff6cab0b */
    unsigned char ff[32];
    memset(ff, 0xff, sizeof ff);
    CHECK_EQ_U(ik_crc32(ff, 32), 0xff6cab0b);
    CHECK_EQ_U(ik_crc32("123456789", 9), 0xcbf43926); /* standard check value */
    /* incremental == one-shot */
    uint32_t r = ik_crc32_update(IK_CRC32_INIT, "1234", 4);
    r = ik_crc32_update(r, "56789", 5);
    CHECK_EQ_U(r ^ 0xffffffffu, 0xcbf43926);
}

static void vector1(void)
{
    unsigned char payload[16], want[64];
    char err[256];
    CHECK_EQ_U(unhex("f0 ff 00 20 09 84 00 08 fe e7 fe e7 fe e7 fe e7", payload), 16);
    size_t wl = unhex("f0ff0020 09840008 fee7fee7 fee7fee7 ffff11df 83040001 55464410 8c4ef108 0224 00000000", want);
    CHECK_EQ_U(wl, 38);
    unsigned char *img;
    size_t len;
    CHECK(ik_pack(payload, 16, &img, &len, err, sizeof err) == 0);
    CHECK_EQ_U(len, 38);
    CHECK_MEM(img, want, 38);
    CHECK(ik_image_check(img, len, err, sizeof err) == 0);
    ik_image_stats st;
    ik_image_stats_of(img, len, &st);
    CHECK_EQ_U(st.sum8, 0x96);
    CHECK_EQ_U(st.sum32, 0x00001096);
    CHECK_EQ_U(st.packets, 1);
    CHECK_EQ_U(st.last_packet, 38);
    /* check mode ignores trailer bytes 18-21 */
    img[36] = 0x5a;
    CHECK(ik_image_check(img, len, err, sizeof err) == 0);
    /* but not a flipped payload byte (CRC) or a damaged trailer head */
    img[9] ^= 1;
    CHECK(ik_image_check(img, len, err, sizeof err) != 0);
    img[9] ^= 1;
    img[16] = 0;
    CHECK(ik_image_check(img, len, err, sizeof err) != 0);
    free(img);
}

static unsigned char *valid_payload(size_t n)
{
    unsigned char *p = malloc(n);
    memset(p, 0xbf, n);
    put32(p, 0x2000FFF0);
    put32(p + 4, 0x08008409);
    return p;
}

static void vector4_limits(void)
{
    char err[256];
    unsigned char *img;
    size_t len;
    unsigned char *p = valid_payload(158697);

    CHECK(ik_pack(p, 158696, &img, &len, err, sizeof err) == 0);
    CHECK_EQ_U(len, 158718);
    CHECK_EQ_U(len % 4, 2);
    CHECK(ik_image_check(img, len, err, sizeof err) == 0);
    free(img);
    CHECK(ik_pack(p, 158697, &img, &len, err, sizeof err) != 0);

    /* padding: 17 bytes -> 20 + 22 = 42, pad bytes are ff */
    CHECK(ik_pack(p, 17, &img, &len, err, sizeof err) == 0);
    CHECK_EQ_U(len, 42);
    CHECK(img[17] == 0xff && img[18] == 0xff && img[19] == 0xff);
    free(img);
    /* already aligned: no padding */
    CHECK(ik_pack(p, 20, &img, &len, err, sizeof err) == 0);
    CHECK_EQ_U(len, 42);
    free(img);

    put32(p, 0x2000FFF4);
    CHECK(ik_pack(p, 64, &img, &len, err, sizeof err) != 0);
    put32(p, 0x2000FFF0);
    CHECK(ik_pack(p, 64, &img, &len, err, sizeof err) == 0);
    free(img);
    put32(p, 0x20000000);
    CHECK(ik_pack(p, 64, &img, &len, err, sizeof err) != 0); /* must be strictly above */
    put32(p, 0x2000FFEE);
    CHECK(ik_pack(p, 64, &img, &len, err, sizeof err) != 0); /* unaligned */
    put32(p, 0x2000FFF0);

    put32(p + 4, 0x08008400); /* even */
    CHECK(ik_pack(p, 64, &img, &len, err, sizeof err) != 0);
    put32(p + 4, 0x08008441); /* 0x08008440 is past a 64-byte payload */
    CHECK(ik_pack(p, 64, &img, &len, err, sizeof err) != 0);
    put32(p + 4, 0x0800843F); /* last byte of the payload */
    CHECK(ik_pack(p, 64, &img, &len, err, sizeof err) == 0);
    free(img);
    put32(p + 4, 0x080083FF); /* before the payload */
    CHECK(ik_pack(p, 64, &img, &len, err, sizeof err) != 0);
    free(p);
}

static void vector2_prober(const char *path)
{
    size_t len;
    char err[256];
    unsigned char *img = ik_read_file(path, &len);
    CHECK(img != NULL);
    if (!img)
        return;
    CHECK(ik_image_check(img, len, err, sizeof err) == 0);
    CHECK_EQ_U(len, 85918);
    ik_image_stats st;
    ik_image_stats_of(img, len, &st);
    CHECK_EQ_U(st.sum8, 0x48);
    CHECK_EQ_U(st.sum32, 0x008B2E48);
    CHECK_EQ_U(st.packets, 1535);
    CHECK_EQ_U(st.last_packet, 14);
    unsigned char t[22];
    unhex("ff ff 11 df 83 04 00 01 55 46 44 10 02 8c 87 98 02 24 00 00 00 00", t);
    CHECK_MEM(img + len - 22, t, 22);
    CHECK_EQ_U(img[0] | img[1] << 8 | img[2] << 16 | (unsigned)img[3] << 24, 0x2000FFF0);
    CHECK_EQ_U(img[4] | img[5] << 8 | img[6] << 16 | (unsigned)img[7] << 24, 0x08008591);
    printf("  vector 2 (reference prober image) run\n");
    free(img);
}

static void vector3_stock(const char *path)
{
    size_t len;
    char err[256];
    unsigned char *buf = ik_read_file(path, &len);
    CHECK(buf != NULL);
    if (!buf)
        return;
    ik_container c;
    CHECK(ik_container_parse(buf, len, &c, err, sizeof err) == 0);
    CHECK_EQ_U(len, 271024);
    CHECK_EQ_U(c.records_end, 270992);
    CHECK_STR(c.model, "PD-ID120B");
    CHECK_STR(c.fwversion, "B209");
    CHECK_EQ_U(c.rec[0].sum32, 0x0090B5E7);
    CHECK_EQ_U(c.rec[0].version, 0x0224);
    CHECK_EQ_U(c.rec[0].len, 93010);
    CHECK_EQ_U(c.rec[1].sum32, 0x0074a539);
    CHECK_EQ_U(c.rec[1].version, 0x0201);
    CHECK_EQ_U(c.rec[1].len, 74680);
    const unsigned char *m = buf + c.rec[0].offset;
    CHECK(ik_image_check(m, c.rec[0].len, err, sizeof err) == 0);
    ik_image_stats st;
    ik_image_stats_of(m, c.rec[0].len, &st);
    CHECK_EQ_U(st.sum8, 0xE7);
    CHECK_EQ_U(st.sum32, 0x0090B5E7);
    CHECK_EQ_U(st.packets, 1661);
    CHECK_EQ_U(st.last_packet, 50);
    CHECK_EQ_U(m[0] | m[1] << 8 | m[2] << 16 | (unsigned)m[3] << 24, 0x20000800);
    CHECK_EQ_U(m[4] | m[5] << 8 | m[6] << 16 | (unsigned)m[7] << 24, 0x080086C1);
    const unsigned char crcf[4] = {0x48, 0xf2, 0x51, 0xff}, build[2] = {0x02, 0x24};
    CHECK_MEM(m + c.rec[0].len - 10, crcf, 4);
    CHECK_MEM(m + c.rec[0].len - 6, build, 2);
    printf("  vector 3 (stock B2.09 MAIN) run\n");
    free(buf);
}

int main(void)
{
    crc_vectors();
    vector1();
    vector4_limits();
    const char *e = getenv("IK_TEST_PROBER_IMAGE");
    if (e && *e)
        vector2_prober(e);
    else
        printf("  vector 2 skipped (set IK_TEST_PROBER_IMAGE)\n");
    e = getenv("IK_TEST_PFU_CONTAINER");
    if (e && *e)
        vector3_stock(e);
    else
        printf("  vector 3 skipped (set IK_TEST_PFU_CONTAINER)\n");
    TEST_DONE("test_image");
}

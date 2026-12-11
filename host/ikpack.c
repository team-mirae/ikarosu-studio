/* ikpack: ELF or raw payload -> application image for PFU's updater (docs/spec/image.md). */
#include "elf.h"
#include "image.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(void)
{
    fprintf(stderr, "usage: ikpack pack [--raw] <input> -o <image>\n"
                    "       ikpack check <image>\n");
    exit(2);
}

static void report(const uint8_t *img, size_t len)
{
    ik_image_stats st;
    ik_image_stats_of(img, len, &st);
    printf("length      %zu bytes\n", st.len);
    printf("sum8        0x%02x\n", st.sum8);
    printf("sum32       0x%08x\n", st.sum32);
    printf("packets     %zu (last %zu bytes)\n", st.packets, st.last_packet);
}

int main(int argc, char **argv)
{
    char err[256];
    if (argc < 3)
        usage();
    if (strcmp(argv[1], "check") == 0) {
        if (argc != 3)
            usage();
        size_t len;
        uint8_t *img = ik_read_file(argv[2], &len);
        if (!img)
            return 1;
        if (ik_image_check(img, len, err, sizeof err)) {
            fprintf(stderr, "ikpack: %s: %s\n", argv[2], err);
            return 1;
        }
        printf("%s: ok\n", argv[2]);
        report(img, len);
        free(img);
        return 0;
    }
    if (strcmp(argv[1], "pack") != 0)
        usage();
    int raw = 0;
    const char *in = NULL, *out = NULL;
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "--raw") == 0)
            raw = 1;
        else if (strcmp(argv[i], "-o") == 0 && i + 1 < argc)
            out = argv[++i];
        else if (!in)
            in = argv[i];
        else
            usage();
    }
    if (!in || !out)
        usage();
    size_t flen, plen, ilen;
    uint8_t *file = ik_read_file(in, &flen), *payload, *img;
    if (!file)
        return 1;
    if (raw) {
        payload = file;
        plen = flen;
    } else {
        if (ik_elf_payload(file, flen, IK_IMG_BASE, &payload, &plen, err, sizeof err)) {
            fprintf(stderr, "ikpack: %s: %s\n", in, err);
            return 1;
        }
        free(file);
    }
    if (ik_pack(payload, plen, &img, &ilen, err, sizeof err)) {
        fprintf(stderr, "ikpack: %s: %s\n", in, err);
        return 1;
    }
    if (ik_write_file(out, img, ilen))
        return 1;
    printf("%s -> %s\n", in, out);
    report(img, ilen);
    free(payload);
    free(img);
    return 0;
}

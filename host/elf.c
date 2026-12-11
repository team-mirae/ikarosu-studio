#include "elf.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    uint32_t paddr, off, filesz;
} seg_t;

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

static uint32_t u32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint16_t u16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }

static int cmp_seg(const void *a, const void *b)
{
    const seg_t *x = a, *y = b;
    return x->paddr < y->paddr ? -1 : x->paddr > y->paddr;
}

int ik_elf_payload(const uint8_t *elf, size_t len, uint32_t base, uint8_t **out, size_t *outlen, char *err,
                   size_t errlen)
{
    if (len < 52 || memcmp(elf, "\x7f" "ELF", 4) != 0)
        return fail(err, errlen, "not an ELF file");
    if (elf[4] != 1 || elf[5] != 1)
        return fail(err, errlen, "not a 32-bit little-endian ELF");
    if (u16(elf + 18) != 40)
        return fail(err, errlen, "ELF machine is not ARM");
    uint32_t phoff = u32(elf + 28);
    uint16_t phentsize = u16(elf + 42), phnum = u16(elf + 44);
    if (phentsize < 32 || (uint64_t)phoff + (uint64_t)phentsize * phnum > len)
        return fail(err, errlen, "bad program header table");

    seg_t *segs = calloc(phnum ? phnum : 1, sizeof *segs);
    size_t n = 0;
    if (!segs)
        return fail(err, errlen, "out of memory");
    for (unsigned i = 0; i < phnum; i++) {
        const uint8_t *ph = elf + phoff + (size_t)i * phentsize;
        if (u32(ph) != 1 /* PT_LOAD */ || u32(ph + 16) == 0 /* p_filesz */)
            continue;
        seg_t s = {u32(ph + 12), u32(ph + 4), u32(ph + 16)};
        if ((uint64_t)s.off + s.filesz > len) {
            free(segs);
            return fail(err, errlen, "segment %u runs past the end of the file", i);
        }
        segs[n++] = s;
    }
    if (n == 0) {
        free(segs);
        return fail(err, errlen, "no loadable segment");
    }
    qsort(segs, n, sizeof *segs, cmp_seg);
    if (segs[0].paddr != base) {
        uint32_t a = segs[0].paddr;
        free(segs);
        return fail(err, errlen, "first loadable segment is at 0x%08x, not 0x%08x", a, base);
    }
    for (size_t i = 1; i < n; i++) {
        if ((uint64_t)segs[i - 1].paddr + segs[i - 1].filesz > segs[i].paddr) {
            uint32_t a = segs[i].paddr;
            free(segs);
            return fail(err, errlen, "loadable segments overlap at 0x%08x", a);
        }
    }
    uint64_t end = (uint64_t)segs[n - 1].paddr + segs[n - 1].filesz;
    if (end - base > 16u * 1024u * 1024u) {
        free(segs);
        return fail(err, errlen, "loadable segments span more than 16 MiB");
    }
    size_t plen = (size_t)(end - base);
    uint8_t *p = malloc(plen);
    if (!p) {
        free(segs);
        return fail(err, errlen, "out of memory");
    }
    memset(p, 0xFF, plen);
    for (size_t i = 0; i < n; i++)
        memcpy(p + (segs[i].paddr - base), elf + segs[i].off, segs[i].filesz);
    free(segs);
    *out = p;
    *outlen = plen;
    return 0;
}

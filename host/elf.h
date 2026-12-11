/* Minimal ELF32 little-endian reader: loadable segments by load (physical) address. image.md, "Packer". */
#ifndef IK_ELF_H
#define IK_ELF_H

#include <stddef.h>
#include <stdint.h>

/* Builds the flat payload starting at base from the PT_LOAD segments with file bytes, sorted by p_paddr.
 * The first must start at base; overlaps are an error; gaps are 0xFF. *out is malloc'd. 0 = ok. */
int ik_elf_payload(const uint8_t *elf, size_t elflen, uint32_t base, uint8_t **out, size_t *outlen, char *err,
                   size_t errlen);

#endif

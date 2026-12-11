#include "crc32.h"

/* Bitwise, table-free: 256 KiB at 16 MHz is well under a second, and the firmware saves the 1 KiB table
 * (docs/impl/DECISIONS.md, D-CRC). */
uint32_t ik_crc32_update(uint32_t reg, const void *data, size_t len)
{
    const uint8_t *p = (const uint8_t *)data;
    while (len--) {
        reg ^= *p++;
        for (int i = 0; i < 8; i++)
            reg = (reg >> 1) ^ (0xEDB88320u & (0u - (reg & 1u)));
    }
    return reg;
}

uint32_t ik_crc32(const void *data, size_t len)
{
    return ik_crc32_update(IK_CRC32_INIT, data, len) ^ 0xFFFFFFFFu;
}

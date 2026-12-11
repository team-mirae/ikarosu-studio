/* CRC-32 (IEEE 802.3, reflected polynomial 0xEDB88320), shared by firmware and host tools.
 * Spec: docs/spec/image.md (DFU suffix CRC) and docs/spec/console.md (AT+DUMP CRC). */
#ifndef IK_CRC32_H
#define IK_CRC32_H

#include <stddef.h>
#include <stdint.h>

/* Running register form: start with IK_CRC32_INIT, feed bytes, then
 *   zlib-compatible value      = reg ^ 0xFFFFFFFF   (console.md, AT+DUMP)
 *   DFU-suffix value (no xor)  = reg                (image.md, trailer bytes 12-15) */
#define IK_CRC32_INIT 0xFFFFFFFFu

uint32_t ik_crc32_update(uint32_t reg, const void *data, size_t len);

/* zlib crc32() over one buffer. */
uint32_t ik_crc32(const void *data, size_t len);

#endif

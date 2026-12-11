#ifndef IK_UTIL_H
#define IK_UTIL_H
#include <stddef.h>
#include <stdint.h>
/* Reads a whole file (at most 64 MiB). Returns malloc'd buffer or NULL with a message on stderr. */
uint8_t *ik_read_file(const char *path, size_t *len);
int ik_write_file(const char *path, const uint8_t *data, size_t len);
void ik_hex_line(const char *label, const uint8_t *data, size_t len);
#endif

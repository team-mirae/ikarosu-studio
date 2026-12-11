/* Line builder for console replies: no printf, no heap (portable: firmware and host tests). */
#ifndef IK_FMT_H
#define IK_FMT_H

#include <stddef.h>
#include <stdint.h>

#define IK_LINE_MAX 128u /* longest reply line is "+DUMP: " + 8 + 1 + 64 = 80 characters */

typedef struct {
    char buf[IK_LINE_MAX];
    size_t n;
    int overflow;
} ik_line;

void lb_reset(ik_line *l);
void lb_str(ik_line *l, const char *s);
void lb_char(ik_line *l, char c);
void lb_hex(ik_line *l, uint32_t v, unsigned digits); /* lowercase, exactly `digits` digits */
void lb_hexmin(ik_line *l, uint32_t v);               /* lowercase, no leading zeros ("0" for 0) */
void lb_dec(ik_line *l, uint32_t v);
void lb_bytes(ik_line *l, const uint8_t *p, size_t n); /* 2n lowercase hex digits */

#endif

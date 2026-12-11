#include "fmt.h"

static const char hexdig[] = "0123456789abcdef";

void lb_reset(ik_line *l)
{
    l->n = 0;
    l->overflow = 0;
}

void lb_char(ik_line *l, char c)
{
    if (l->n < IK_LINE_MAX)
        l->buf[l->n++] = c;
    else
        l->overflow = 1;
}

void lb_str(ik_line *l, const char *s)
{
    while (*s)
        lb_char(l, *s++);
}

void lb_hex(ik_line *l, uint32_t v, unsigned digits)
{
    while (digits--)
        lb_char(l, hexdig[(v >> (4u * digits)) & 0xFu]);
}

void lb_hexmin(ik_line *l, uint32_t v)
{
    unsigned d = 1;
    while (d < 8 && (v >> (4u * d)) != 0)
        d++;
    lb_hex(l, v, d);
}

void lb_dec(ik_line *l, uint32_t v)
{
    char t[10];
    unsigned n = 0;
    do {
        t[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    while (n)
        lb_char(l, t[--n]);
}

void lb_bytes(ik_line *l, const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        lb_char(l, hexdig[p[i] >> 4]);
        lb_char(l, hexdig[p[i] & 0xFu]);
    }
}

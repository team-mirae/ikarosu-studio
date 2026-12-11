/* Minimal test harness: CHECK continues, counts failures; main returns non-zero if any failed. */
#ifndef IK_CHECK_H
#define IK_CHECK_H
#include <stdio.h>
#include <string.h>

static int ik_failures, ik_checks;

#define CHECK(cond)                                                                                     \
    do {                                                                                                \
        ik_checks++;                                                                                    \
        if (!(cond)) {                                                                                  \
            ik_failures++;                                                                              \
            fprintf(stderr, "%s:%d: CHECK failed: %s\n", __FILE__, __LINE__, #cond);                    \
        }                                                                                               \
    } while (0)

#define CHECK_EQ_U(a, b)                                                                                \
    do {                                                                                                \
        unsigned long long _a = (unsigned long long)(a), _b = (unsigned long long)(b);                  \
        ik_checks++;                                                                                    \
        if (_a != _b) {                                                                                 \
            ik_failures++;                                                                              \
            fprintf(stderr, "%s:%d: %s == %s failed: 0x%llx != 0x%llx\n", __FILE__, __LINE__, #a, #b,   \
                    _a, _b);                                                                            \
        }                                                                                               \
    } while (0)

#define CHECK_MEM(a, b, n)                                                                              \
    do {                                                                                                \
        ik_checks++;                                                                                    \
        if (memcmp((a), (b), (n)) != 0) {                                                               \
            ik_failures++;                                                                              \
            fprintf(stderr, "%s:%d: bytes differ: %s vs %s\n", __FILE__, __LINE__, #a, #b);             \
            const unsigned char *_x = (const unsigned char *)(a), *_y = (const unsigned char *)(b);     \
            for (size_t _i = 0; _i < (size_t)(n); _i++)                                                 \
                if (_x[_i] != _y[_i]) {                                                                 \
                    fprintf(stderr, "  first difference at %zu: %02x vs %02x\n", _i, _x[_i], _y[_i]);   \
                    break;                                                                              \
                }                                                                                       \
        }                                                                                               \
    } while (0)

#define CHECK_STR(a, b)                                                                                 \
    do {                                                                                                \
        ik_checks++;                                                                                    \
        if (strcmp((a), (b)) != 0) {                                                                    \
            ik_failures++;                                                                              \
            fprintf(stderr, "%s:%d: %s == %s failed:\n  got  \"%s\"\n  want \"%s\"\n", __FILE__,        \
                    __LINE__, #a, #b, (a), (b));                                                        \
        }                                                                                               \
    } while (0)

#define TEST_DONE(name)                                                                                 \
    do {                                                                                                \
        printf("%-16s %d checks, %d failed\n", name, ik_checks, ik_failures);                           \
        return ik_failures ? 1 : 0;                                                                     \
    } while (0)

/* Parses "f0ff0020 09 84..." (spaces ignored) into out; returns byte count. */
static inline size_t unhex(const char *s, unsigned char *out)
{
    size_t n = 0;
    int hi = -1;
    for (; *s; s++) {
        int v;
        if (*s >= '0' && *s <= '9') v = *s - '0';
        else if (*s >= 'a' && *s <= 'f') v = *s - 'a' + 10;
        else if (*s >= 'A' && *s <= 'F') v = *s - 'A' + 10;
        else continue;
        if (hi < 0) hi = v;
        else { out[n++] = (unsigned char)(hi << 4 | v); hi = -1; }
    }
    return n;
}
#endif

/* Freestanding stand-in: TinyUSB includes <inttypes.h> but only needs <stdint.h> without logging. */
#ifndef IK_LIBC_INTTYPES_H
#define IK_LIBC_INTTYPES_H
#include <stdint.h>
#define PRIu32 "lu"
#define PRIx32 "lx"
#define PRId32 "ld"
#endif

/* PFU firmware container (PD-ID120_B209_JP.bin): docs/spec/firmup.md, "PFU container". */
#ifndef IK_CONTAINER_H
#define IK_CONTAINER_H

#include <stddef.h>
#include <stdint.h>

#define IK_CONTAINER_RECORDS 6

typedef struct {
    char     tag[5];     /* "MAIN", "BT  ", "TP1 " ... NUL-terminated */
    uint32_t sum32;      /* from the header */
    uint16_t version;
    uint32_t len;        /* payload length */
    size_t   offset;     /* payload offset in the container */
} ik_record;

typedef struct {
    ik_record rec[IK_CONTAINER_RECORDS];
    char model[17];
    char fwversion[17];
    size_t records_end;
} ik_container;

/* Parses and checks every record header, its sum and the tail. 0 = ok. */
int ik_container_parse(const uint8_t *buf, size_t len, ik_container *c, char *err, size_t errlen);

#define IK_EXPECTED_MODEL "PD-ID120B"

#endif

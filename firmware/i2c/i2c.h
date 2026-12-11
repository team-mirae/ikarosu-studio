/* Bit-banged I2C master for the PB9/PB8 bus: docs/spec/i2c.md. Read-only by construction: the only bytes ever
 * written after an address are register or memory-address selects, always followed by a repeated START. */
#ifndef IK_I2C_H
#define IK_I2C_H

#include <stdint.h>

typedef enum {
    IK_I2C_OK = 0,
    IK_I2C_NACK,     /* "ERROR: no ack" */
    IK_I2C_TIMEOUT,  /* "ERROR: bus timeout" */
    IK_I2C_NOT_IDLE, /* "ERROR: both lines must idle high" */
} ik_i2c_status;

#define IK_I2C_HALF_US 10u      /* each SCL phase 10 us: about 50 kHz (spec: at least 5 us) */
#define IK_I2C_STRETCH_MS 1000u /* never give up on a stretch earlier than this */
#define IK_I2C_SCAN_FIRST 0x08u
#define IK_I2C_SCAN_LAST 0x77u

/* Probes 0x08-0x77; found[] receives acknowledging addresses (room for 112). */
ik_i2c_status ik_i2c_scan(uint32_t t_op_ms, uint8_t *found, unsigned *nfound);

/* START, addr+R, n bytes, STOP. */
ik_i2c_status ik_i2c_read(uint8_t addr, uint8_t *buf, unsigned n, uint32_t t_op_ms);

/* START, addr+W, sel[0..nsel), repeated START, addr+R, n bytes, STOP. nsel is 1 (register) or 2 (EEPROM). */
ik_i2c_status ik_i2c_select_read(uint8_t addr, const uint8_t *sel, unsigned nsel, uint8_t *buf, unsigned n,
                                 uint32_t t_op_ms);

#endif

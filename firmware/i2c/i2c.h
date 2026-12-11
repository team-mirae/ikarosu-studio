/* Bit-banged I2C master for the PB9/PB8 bus: docs/spec/i2c.md. The read functions only ever send register or
 * memory-address selects, followed by a repeated START. ik_i2c_write is the one function that sends data bytes;
 * it is called only by the guarded EEPROM writer (eeprom.c), never with a caller-chosen device address. */
#ifndef IK_I2C_H
#define IK_I2C_H

#include <stdint.h>

typedef enum {
    IK_I2C_OK = 0,
    IK_I2C_NACK,     /* "ERROR: no ack" */
    IK_I2C_TIMEOUT,  /* "ERROR: bus timeout" */
    IK_I2C_NOT_IDLE, /* "ERROR: both lines must idle high" */
    IK_I2C_BUSY,     /* a transfer is already in progress (called from inside one); nothing was done */
    IK_I2C_DATA_NACK /* ik_i2c_write: a data byte was not acknowledged (EEPROM write protect); STOP sent */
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

/* START, addr+W, sel[0..nsel), data[0..n), STOP. The STOP follows the last acknowledged byte, which starts an
 * EEPROM's write cycle; a NACKed data byte ends in STOP and IK_I2C_DATA_NACK. */
ik_i2c_status ik_i2c_write(uint8_t addr, const uint8_t *sel, unsigned nsel, const uint8_t *data, unsigned n,
                           uint32_t t_op_ms);

/* START, addr+W, STOP: OK if acknowledged, NACK if not (an EEPROM in its write cycle). */
ik_i2c_status ik_i2c_probe(uint8_t addr, uint32_t t_op_ms);

/* Whether a transfer is in progress (system code reached from a wait inside one must not start another). */
int ik_i2c_in_use(void);

#endif

/*
 * The EEPROM at 0x54 (docs/spec/eeprom.md; part identified as Westberry WB24C256): reads, and the one guarded
 * write path. Every write is checked here, not only by callers:
 *   - device 0x54 only (a constant; the Identification Page at 0x5C can never be addressed for a write);
 *   - offsets 0x3C00-0x5A8F only (our settings record and profile slots; stock's blocks and the factory block are
 *     outside);
 *   - 1-16 bytes, never crossing a 16-byte boundary (inside one 64-byte page, so no wrap-around).
 * Each chunk: WP (PB7) low, write, ACK-poll the write cycle (at most 10 ms), WP released, read back and compare.
 * Any failure stops all further writes until the next start. Portable: the WP pin is a hook.
 */
#ifndef IK_EEPROM_H
#define IK_EEPROM_H

#include <stdbool.h>
#include <stdint.h>

#define IK_EE_DEVICE 0x54u
#define IK_EE_WRITABLE_FIRST 0x3C00u
#define IK_EE_WRITABLE_END 0x5A90u /* exclusive */
#define IK_EE_CHUNK 16u
#define IK_EE_CYCLE_MS 10u         /* tWR is 3 ms at most (datasheet 6.3) */

typedef enum {
    IK_EE_OK = 0,
    IK_EE_REFUSED,   /* outside our area, empty, too long or crossing a 16-byte boundary: nothing sent */
    IK_EE_STOPPED,   /* writes stopped after an earlier failure: nothing sent */
    IK_EE_BUSY,      /* the bus is in use (called from inside a transfer): nothing sent, try later */
    IK_EE_BUS,       /* bus error (no ack, timeout, lines not idle) */
    IK_EE_PROTECTED, /* data bytes not acknowledged: write protect is high; nothing written */
    IK_EE_CYCLE,     /* the write cycle did not end within 10 ms */
    IK_EE_VERIFY,    /* read back differs */
    IK_EE_PRESENCE,  /* console only: the presence chord is needed (request now pending) */
} ik_ee_status;

/* Hook: drive the write-protect pin low (1) or release it to its idle state (0). */
void ik_ee_wp_low(int low);

/* Reads n (1-32) bytes at off. 0 = ok. */
int ik_ee_read(uint16_t off, uint8_t *buf, unsigned n);

ik_ee_status ik_ee_write(uint16_t off, const uint8_t *data, unsigned n);

/* Writes stopped by a failure (sticky until restart), and the failure that stopped them. */
bool ik_ee_stopped(void);
ik_ee_status ik_ee_stop_reason(void);
const char *ik_ee_status_text(ik_ee_status st);

/* For host tests: clears the stop. */
void ik_ee_reset(void);

#endif

/* Debounce of matrix.md: per position, a change is accepted after 5 consecutive scans (1 ms apart) read the new
 * state. Portable. */
#ifndef IK_DEBOUNCE_H
#define IK_DEBOUNCE_H

#include <stdint.h>

#define DB_ROWS 7 /* scanned rows 0-6 */
#define DB_COLS 15
#define DB_SCANS 5

typedef struct {
    uint16_t state[DB_ROWS]; /* debounced: bit c = column c closed */
    uint8_t count[DB_ROWS][DB_COLS];
} ik_debounce;

/* One scan's raw reading (bit c = column c read closed). Returns non-zero if any debounced state changed. */
int ik_debounce_step(ik_debounce *d, const uint16_t raw[DB_ROWS]);

#endif

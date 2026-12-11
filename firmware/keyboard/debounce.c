#include "debounce.h"

int ik_debounce_step(ik_debounce *d, const uint16_t raw[DB_ROWS])
{
    int changed = 0;
    for (unsigned r = 0; r < DB_ROWS; r++) {
        uint16_t diff = (uint16_t)(raw[r] ^ d->state[r]);
        for (unsigned c = 0; c < DB_COLS; c++) {
            if (!(diff & (1u << c))) {
                d->count[r][c] = 0;
            } else if (++d->count[r][c] >= DB_SCANS) {
                d->state[r] ^= (uint16_t)(1u << c);
                d->count[r][c] = 0;
                changed = 1;
            }
        }
    }
    return changed;
}

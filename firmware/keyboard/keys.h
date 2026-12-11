/*
 * Key processing: matrix events -> layer state and HID report state. Portable.
 * The key-processing and USB HID specs are still to be written; the semantics here follow keymap.md ("QMK
 * semantics": momentary layers, transparency, release on the layer of the press) and are recorded in
 * docs/impl/DECISIONS.md (D-KEYS, D-HID).
 */
#ifndef IK_KEYS_H
#define IK_KEYS_H

#include <stdbool.h>
#include <stdint.h>

#include "keymap.h"

#define KB_USAGE_MAX 0xA7u                     /* keyboard usages 0x00-0xA7 travel in the bitmap */
#define KB_BITMAP_BYTES ((KB_USAGE_MAX + 1u) / 8u) /* 21 */
#define KB_NKRO_REPORT_LEN (1u + KB_BITMAP_BYTES)  /* modifiers + bitmap = 22 */
#define KB_BOOT_REPORT_LEN 8u

typedef struct {
    uint8_t usage_count[KB_USAGE_MAX + 1]; /* keys holding each keyboard usage */
    uint8_t mod_count[8];                  /* E0-E7, from modifier keys and modded keys */
    uint8_t layer_count[KM_LAYERS];        /* MO() keys holding each layer */
    uint8_t button_count[5];               /* mouse buttons 1-5 */
    uint16_t consumer;                     /* consumer usage of the last consumer key held, 0 = none */
    uint16_t consumer_code;                /* the keycode that set it */
    uint8_t system;                        /* 1 power down, 2 sleep, 3 wake, 0 = none */
    uint16_t system_code;
    uint16_t action[KM_ROWS][KM_COLS];     /* keycode resolved at press, used at release */
    uint8_t held[KM_ROWS][KM_COLS];
} ik_keys;

void ik_keys_init(ik_keys *k);

/* The keycode a press at (row, col) resolves to with the current layers: the highest active layer whose entry is
 * not transparent; layer 0 is always active. */
uint16_t ik_keys_resolve(const ik_keys *k, const ik_keymap *km, unsigned row, unsigned col);

void ik_keys_event(ik_keys *k, const ik_keymap *km, unsigned row, unsigned col, bool pressed);

/* Matrix positions that are never keys from the scan: the DIP switches (6,0)-(6,5) and the virtual pad positions
 * (matrix.md). */
bool ik_keys_scan_position_is_key(unsigned row, unsigned col);

void ik_keys_nkro_report(const ik_keys *k, uint8_t out[KB_NKRO_REPORT_LEN]);
void ik_keys_boot_report(const ik_keys *k, uint8_t out[KB_BOOT_REPORT_LEN]);
uint8_t ik_keys_buttons(const ik_keys *k);

#endif

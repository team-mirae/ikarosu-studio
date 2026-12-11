/* Keymap shape, default keymap and stock translation: docs/spec/keymap.md. Portable. */
#ifndef IK_KEYMAP_H
#define IK_KEYMAP_H

#include <stdint.h>

#define KM_LAYERS 4
#define KM_ROWS 8
#define KM_COLS 15

typedef uint16_t ik_keymap[KM_LAYERS][KM_ROWS][KM_COLS];

extern const ik_keymap ik_default_keymap;

/* keymap.md "Stock numbering -> ours". */
uint16_t ik_keycode_from_stock(uint16_t stock);

#endif

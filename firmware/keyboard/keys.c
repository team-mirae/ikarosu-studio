#include "keys.h"

#include <string.h>

#define KC_TRANSPARENT 0x0001u
#define KC_MO_BASE 0x5220u /* MO(n) = 0x5220 | n */

void ik_keys_init(ik_keys *k) { memset(k, 0, sizeof *k); }

static bool layer_active(const ik_keys *k, unsigned l) { return l == 0 || k->layer_count[l] > 0; }

uint16_t ik_keys_resolve(const ik_keys *k, const ik_keymap *km, unsigned row, unsigned col)
{
    for (int l = KM_LAYERS - 1; l >= 0; l--) {
        if (!layer_active(k, (unsigned)l))
            continue;
        uint16_t kc = (*km)[l][row][col];
        if (kc != KC_TRANSPARENT)
            return kc;
    }
    return 0x0000;
}

bool ik_keys_scan_position_is_key(unsigned row, unsigned col)
{
    if (row >= 7)
        return false; /* row 7 is virtual */
    if (row == 6 && col <= 5)
        return false; /* DIP switches */
    if ((row == 5 || row == 6) && (col == 11 || col == 12))
        return false; /* gesture-pad positions: set by the pad driver alone */
    return true;
}

/* QMK basic codes 0xA8-0xBE -> HID consumer usages. */
static uint16_t consumer_usage(uint16_t kc)
{
    static const uint16_t map[] = {
        0x00E2, /* A8 mute */          0x00E9, /* A9 volume up */     0x00EA, /* AA volume down */
        0x00B5, /* AB next track */    0x00B6, /* AC previous */      0x00B7, /* AD stop */
        0x00CD, /* AE play/pause */    0x0183, /* AF media select */  0x00B8, /* B0 eject */
        0x018A, /* B1 mail */          0x0192, /* B2 calculator */    0x0194, /* B3 my computer */
        0x0221, /* B4 www search */    0x0223, /* B5 www home */      0x0224, /* B6 www back */
        0x0225, /* B7 www forward */   0x0226, /* B8 www stop */      0x0227, /* B9 www refresh */
        0x022A, /* BA www favorites */ 0x00B3, /* BB fast forward */  0x00B4, /* BC rewind */
        0x006F, /* BD brightness up */ 0x0070, /* BE brightness down */
    };
    return map[kc - 0x00A8];
}

static void usage_update(ik_keys *k, uint8_t usage, bool down)
{
    if (usage >= 0xE0 && usage <= 0xE7) {
        uint8_t *c = &k->mod_count[usage - 0xE0];
        *c = down ? (uint8_t)(*c + 1) : (*c ? (uint8_t)(*c - 1) : 0);
    } else if (usage <= KB_USAGE_MAX) {
        uint8_t *c = &k->usage_count[usage];
        *c = down ? (uint8_t)(*c + 1) : (*c ? (uint8_t)(*c - 1) : 0);
    }
}

/* QK_MODS (0x0100-0x1FFF): bits 8-11 Ctrl, Shift, Alt, GUI; bit 12 = right-hand modifiers. */
static void mods_update(ik_keys *k, uint16_t kc, bool down)
{
    unsigned m = (kc >> 8) & 0x0Fu, right = (kc >> 12) & 1u;
    for (unsigned i = 0; i < 4; i++)
        if (m & (1u << i))
            usage_update(k, (uint8_t)(0xE0 + i + 4u * right), down);
}

static void apply(ik_keys *k, uint16_t kc, bool down)
{
    if (kc <= 0x0003u) {
        return; /* none, transparent, (QMK's 0x02/0x03 error codes) */
    } else if (kc <= 0x00A4u || (kc >= 0x00E0 && kc <= 0x00E7)) { /* keyboard usages, modifiers */
        usage_update(k, (uint8_t)kc, down);
    } else if (kc >= 0x00A5 && kc <= 0x00A7) {
        if (down) {
            k->system = (uint8_t)(kc - 0x00A5 + 1u);
            k->system_code = kc;
        } else if (k->system_code == kc) {
            k->system = 0;
            k->system_code = 0;
        }
    } else if (kc >= 0x00A8 && kc <= 0x00BE) {
        if (down) {
            k->consumer = consumer_usage(kc);
            k->consumer_code = kc;
        } else if (k->consumer_code == kc) {
            k->consumer = 0;
            k->consumer_code = 0;
        }
    } else if (kc >= 0x00D1 && kc <= 0x00D5) {
        uint8_t *c = &k->button_count[kc - 0x00D1];
        *c = down ? (uint8_t)(*c + 1) : (*c ? (uint8_t)(*c - 1) : 0);
    } else if (kc >= 0x0100 && kc <= 0x1FFF) {
        mods_update(k, kc, down);
        usage_update(k, (uint8_t)(kc & 0xFF), down);
    } else if ((kc & 0xFFE0u) == KC_MO_BASE && (kc & 0x1Fu) < KM_LAYERS) {
        uint8_t *c = &k->layer_count[kc & 0x1Fu];
        *c = down ? (uint8_t)(*c + 1) : (*c ? (uint8_t)(*c - 1) : 0);
    }
    /* Mouse movement and wheel keys, custom codes 0x7E00-0x7E28 and everything else: nothing yet. */
}

void ik_keys_event(ik_keys *k, const ik_keymap *km, unsigned row, unsigned col, bool pressed)
{
    if (row >= KM_ROWS || col >= KM_COLS)
        return;
    if (pressed) {
        if (k->held[row][col])
            return;
        uint16_t kc = ik_keys_resolve(k, km, row, col);
        k->held[row][col] = 1;
        k->action[row][col] = kc;
        apply(k, kc, true);
    } else {
        if (!k->held[row][col])
            return;
        k->held[row][col] = 0;
        apply(k, k->action[row][col], false); /* release on the layer of the press */
    }
}

static uint8_t mods(const ik_keys *k)
{
    uint8_t m = 0;
    for (unsigned i = 0; i < 8; i++)
        if (k->mod_count[i])
            m |= (uint8_t)(1u << i);
    return m;
}

void ik_keys_nkro_report(const ik_keys *k, uint8_t out[KB_NKRO_REPORT_LEN])
{
    memset(out, 0, KB_NKRO_REPORT_LEN);
    out[0] = mods(k);
    for (unsigned u = 4; u <= KB_USAGE_MAX; u++)
        if (k->usage_count[u])
            out[1 + u / 8] |= (uint8_t)(1u << (u % 8));
}

void ik_keys_boot_report(const ik_keys *k, uint8_t out[KB_BOOT_REPORT_LEN])
{
    memset(out, 0, KB_BOOT_REPORT_LEN);
    out[0] = mods(k);
    unsigned n = 0;
    for (unsigned u = 4; u <= KB_USAGE_MAX; u++) {
        if (!k->usage_count[u])
            continue;
        if (n == 6) { /* more than six keys: boot protocol's phantom state */
            memset(out + 2, 0x01, 6);
            return;
        }
        out[2 + n++] = (uint8_t)u;
    }
}

uint8_t ik_keys_buttons(const ik_keys *k)
{
    uint8_t b = 0;
    for (unsigned i = 0; i < 5; i++)
        if (k->button_count[i])
            b |= (uint8_t)(1u << i);
    return b;
}

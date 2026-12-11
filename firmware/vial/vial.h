/*
 * Vial / VIA raw-HID protocol for the keyboard firmware (docs/spec/vial.md): VIA protocol 9, Vial protocol 6,
 * command set and unlock gate after team-mirae/ikarosu's Vial spec, on this board's 8 x 15 matrix. Vial edits the
 * active profile's four layers (user decision 2026-12-11). Keycodes are Vial numbering throughout, stored as is.
 * Portable: time, the DIP SW1 state and the keymaps come in through ik_vial_env.
 */
#ifndef IK_VIAL_H
#define IK_VIAL_H

#include <stdbool.h>
#include <stdint.h>

#include "../keyboard/keymap.h"
#include "../keyboard/presence.h"

#define VIAL_REPORT 32u
#define VIAL_IDLE_LOCK_MS 600000u /* 10 min without a write */
#define VIAL_CRITICAL_WINDOW_MS 10000u
#define VIAL_ENTRIES_PER_LAYER (KM_ROWS * KM_COLS) /* 120 */

typedef struct {
    bool unlocked, in_progress;
    uint64_t last_write, critical_until;
    uint8_t changed;      /* bit p: profile p changed since the caller last cleared it (save scheduling) */
    bool bootloader;      /* 0x0B accepted: the caller enters PFU's updater */
} ik_vial;

typedef struct {
    uint64_t now;
    bool sw1;                     /* DIP SW1 ON: every chord request granted at once */
    ik_keymap *profiles;          /* [4], editable */
    const ik_keymap *defaults;    /* [4], built-in */
    unsigned active;              /* profile Vial edits */
    uint32_t firmware_version;
} ik_vial_env;

void ik_vial_init(ik_vial *v);

/* Takes a completed chord from the presence module (call every pass). */
void ik_vial_tick(ik_vial *v, ik_presence *p, uint64_t now);

/* One 32-byte request. Returns true and fills resp when a reply is due (every request except an accepted
 * bootloader jump). */
bool ik_vial_request(ik_vial *v, ik_presence *p, const ik_vial_env *e, const uint8_t req[VIAL_REPORT],
                     uint8_t resp[VIAL_REPORT]);

/* Matrix positions shown by the definition (only those take writes). */
bool ik_vial_is_key(unsigned row, unsigned col);

#endif

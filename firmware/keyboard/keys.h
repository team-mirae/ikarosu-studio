/*
 * Key processing: matrix events -> layers, profiles, ANSI compatibility mode, controls state and an ordered queue
 * of keyboard reports. Portable. Semantics in docs/spec/keymap.md and controls.md; implementation choices in
 * docs/impl/DECISIONS.md (D-KEYS, D-HID, D-PROFILES, D-ANSI, D-REPORT-ORDER).
 */
#ifndef IK_KEYS_H
#define IK_KEYS_H

#include <stdbool.h>
#include <stdint.h>

#include "keymap.h"

#define KB_USAGE_MAX 0xA7u                         /* keyboard usages 0x00-0xA7 travel in the bitmap */
#define KB_BITMAP_BYTES ((KB_USAGE_MAX + 1u) / 8u) /* 21 */
#define KB_NKRO_REPORT_LEN (1u + KB_BITMAP_BYTES)  /* modifiers + bitmap = 22 */
#define KB_BOOT_REPORT_LEN 8u
#define KB_PROFILES 4u
#define KB_QUEUE 8u

/* Custom keycodes (controls.md; Vial's 0x7E00 + index). */
#define KC_CUSTOM 0x7E00u
enum {
    CK_USB = 0, CK_BT_1, CK_BT_2, CK_BT_3, CK_BT_4, CK_PAIR_1, CK_PAIR_2, CK_PAIR_3, CK_PAIR_4, CK_BATTERY,
    CK_PADS_ON = 10, CK_PADS_OFF, CK_PADS_TOGGLE, /* 13-24: per pad on/off/toggle, SL FL FR SR */
    CK_STICK_FASTER = 25, CK_STICK_SLOWER, CK_STICK_1, /* 27-36: Stick 1-10 */
    CK_ACCEL_ON = 37, CK_ACCEL_OFF, CK_ACCEL_TOGGLE,
    CK_PAIR = 40,
    CK_PROFILE_1 = 41, CK_PROFILE_2, CK_PROFILE_3, CK_PROFILE_4,
    CK_ANSI = 45,
    CK_NSCROLL_ON = 46, CK_NSCROLL_OFF, CK_NSCROLL_TOGGLE,
    CK_NPOINT_ON = 49, CK_NPOINT_OFF, CK_NPOINT_TOGGLE,
    CK_COUNT = 52,
};

typedef struct {
    uint16_t kc;  /* what the press applied: a keycode, or LSFT(usage) for an ANSI translation; 0 = nothing */
    uint8_t lift; /* ANSI "Shift lifted" */
} ik_action;

typedef struct {
    /* report state */
    uint8_t usage_count[KB_USAGE_MAX + 1];
    uint8_t mod_count[8];
    uint8_t phys_shift;  /* Shift keys physically held (for the ANSI table) */
    uint8_t lift_count;  /* keys that need Shift lifted */
    uint8_t layer_count[KM_LAYERS];
    uint8_t button_count[5];
    uint16_t consumer, consumer_code;
    uint8_t system;
    uint16_t system_code;
    ik_action action[KM_ROWS][KM_COLS];
    uint8_t held[KM_ROWS][KM_COLS];

    /* ordered keyboard reports waiting to be sent */
    uint8_t queue[KB_QUEUE][KB_NKRO_REPORT_LEN];
    unsigned q_head, q_n;
    uint8_t last[KB_NKRO_REPORT_LEN]; /* state after the last queued report */

    /* controls (controls.md); all but profile and ansi are saved in the EEPROM settings record */
    uint8_t profile;        /* 0-3 */
    bool ansi;              /* ANSI compatibility mode */
    uint8_t natural_scroll; /* bit p: natural scrolling in profile p */
    uint8_t natural_point;  /* bit p: natural pointing in profile p */
    uint8_t pads;           /* bit 0 SL, 1 FL, 2 FR, 3 SR */
    uint8_t stick;          /* 1-10 */
    bool accel;

    /* output, Bluetooth and battery controls (0-9, 40) for the keyboard task: custom index + 1, 0 = none */
    uint8_t control_req;
} ik_keys;

void ik_keys_init(ik_keys *k);

/* The four built-in profiles (keymap.md "Profiles"). */
void ik_profiles_default(ik_keymap out[KB_PROFILES]);

uint16_t ik_keys_resolve(const ik_keys *k, const ik_keymap *km, unsigned row, unsigned col);
void ik_keys_event(ik_keys *k, const ik_keymap profiles[KB_PROFILES], unsigned row, unsigned col, bool pressed);
bool ik_keys_scan_position_is_key(unsigned row, unsigned col);

/* Next keyboard report in order (each a complete NKRO report). False when none is waiting. */
bool ik_keys_pop_report(ik_keys *k, uint8_t out[KB_NKRO_REPORT_LEN]);
/* The current keyboard state as one report (after everything queued). */
void ik_keys_nkro_report(const ik_keys *k, uint8_t out[KB_NKRO_REPORT_LEN]);
void ik_boot_from_nkro(const uint8_t nkro[KB_NKRO_REPORT_LEN], uint8_t boot[KB_BOOT_REPORT_LEN]);
uint8_t ik_keys_buttons(const ik_keys *k);

#endif

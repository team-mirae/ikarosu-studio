#include "keys.h"

#include <string.h>

#define KC_TRANSPARENT 0x0001u
#define KC_MO_BASE 0x5220u /* MO(n) = 0x5220 | n */
#define LSFT(u) (0x0200u | (u))
#define MOD_SHIFTS 0x22u /* left and right Shift in the modifier byte */

void ik_keys_init(ik_keys *k)
{
    memset(k, 0, sizeof *k);
    k->natural_point = k->natural_scroll = 1u << 1; /* profile 2 reverses both (keymap.md "Profiles") */
    k->pads = 0x0F;
    k->stick = 5;
    k->accel = true;
}

/* ---------------------------------------------------------------------------------------------- profiles */

void ik_profiles_default(ik_keymap out[KB_PROFILES])
{
    for (unsigned p = 0; p < KB_PROFILES; p++)
        memcpy(out[p], ik_default_keymap, sizeof(ik_keymap));
    /* Profile 2: PC bottom row. ◇ = Win, Alt = Alt, 英数 -> 無変換, かな -> 変換; カタカナ, right Alt as profile 1. */
    for (unsigned l = 0; l < 2; l++) {
        out[1][l][4][2] = 0x00E3;
        out[1][l][4][3] = 0x00E2;
        out[1][l][4][4] = 0x008B;
        out[1][l][4][6] = 0x008A;
    }
    /* Fn2 + 無変換 / 変換: mouse buttons 4 and 5 (back, forward) where profile 1 has Cmd+[ / Cmd+]. */
    out[1][2][4][4] = 0x00D4;
    out[1][2][4][6] = 0x00D5;
}

/* ------------------------------------------------------------------------------------------------ layers */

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

/* ------------------------------------------------------------------------------------------ report state */

static uint8_t mods(const ik_keys *k)
{
    uint8_t m = 0;
    for (unsigned i = 0; i < 8; i++)
        if (k->mod_count[i])
            m |= (uint8_t)(1u << i);
    if (k->lift_count)
        m &= (uint8_t)~MOD_SHIFTS;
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

/* Queues the current state as the next report, if it differs from the last one queued. On overflow the oldest
 * report is dropped: the final state is always right, only intermediate ordering steps can be lost. */
static void snapshot(ik_keys *k)
{
    uint8_t r[KB_NKRO_REPORT_LEN];
    ik_keys_nkro_report(k, r);
    if (memcmp(r, k->last, sizeof r) == 0)
        return;
    memcpy(k->last, r, sizeof r);
    if (k->q_n == KB_QUEUE) {
        k->q_head = (k->q_head + 1u) % KB_QUEUE;
        k->q_n--;
    }
    memcpy(k->queue[(k->q_head + k->q_n) % KB_QUEUE], r, sizeof r);
    k->q_n++;
}

bool ik_keys_pop_report(ik_keys *k, uint8_t out[KB_NKRO_REPORT_LEN])
{
    if (!k->q_n)
        return false;
    memcpy(out, k->queue[k->q_head], KB_NKRO_REPORT_LEN);
    k->q_head = (k->q_head + 1u) % KB_QUEUE;
    k->q_n--;
    return true;
}

void ik_boot_from_nkro(const uint8_t nkro[KB_NKRO_REPORT_LEN], uint8_t boot[KB_BOOT_REPORT_LEN])
{
    memset(boot, 0, KB_BOOT_REPORT_LEN);
    boot[0] = nkro[0];
    unsigned n = 0;
    for (unsigned u = 4; u <= KB_USAGE_MAX; u++) {
        if (!(nkro[1 + u / 8] & (1u << (u % 8))))
            continue;
        if (n == 6) { /* more than six keys: boot protocol's phantom state */
            memset(boot + 2, 0x01, 6);
            return;
        }
        boot[2 + n++] = (uint8_t)u;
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

static void count(uint8_t *c, bool down) { *c = down ? (uint8_t)(*c + 1) : (*c ? (uint8_t)(*c - 1) : 0); }

static void usage_update(ik_keys *k, uint8_t usage, bool down)
{
    if (usage >= 0xE0 && usage <= 0xE7)
        count(&k->mod_count[usage - 0xE0], down);
    else if (usage <= KB_USAGE_MAX)
        count(&k->usage_count[usage], down);
}

/* QK_MODS (0x0100-0x1FFF): bits 8-11 Ctrl, Shift, Alt, GUI; bit 12 = right-hand modifiers. */
static void mods_update(ik_keys *k, uint16_t kc, bool down)
{
    unsigned m = (kc >> 8) & 0x0Fu, right = (kc >> 12) & 1u;
    for (unsigned i = 0; i < 4; i++)
        if (m & (1u << i))
            usage_update(k, (uint8_t)(0xE0 + i + 4u * right), down);
}

/* --------------------------------------------------------------------------------------- ANSI mode table */

/* ANSI compatibility mode (controls.md, adopted from team-mirae/ikarosu docs/ansi-mode.md): what a JIS key sends
 * to a host set to US ANSI. `alone` / `shifted`: 0 = unchanged, LSFT(u) = Shift+u, plain u with lift = 1 for
 * "Shift lifted", 0xFFFF = nothing. */
static const struct {
    uint8_t jis;
    uint16_t alone, shifted;
    uint8_t lift_shifted;
} ansi_table[] = {
    {0x1F, 0, LSFT(0x34), 0},      /* 2: "  */
    {0x23, 0, LSFT(0x24), 0},      /* 6: &  */
    {0x24, 0, 0x34, 1},            /* 7: '  */
    {0x25, 0, LSFT(0x26), 0},      /* 8: (  */
    {0x26, 0, LSFT(0x27), 0},      /* 9: )  */
    {0x27, 0, 0xFFFF, 0},          /* 0: nothing with Shift */
    {0x2D, 0, 0x2E, 1},            /* -: =  */
    {0x2E, LSFT(0x23), LSFT(0x35), 0}, /* ^ ~ */
    {0x89, 0x31, LSFT(0x31), 0},   /* ¥: \ |  */
    {0x2F, LSFT(0x1F), 0x35, 1},   /* @ `  */
    {0x30, 0x2F, LSFT(0x2F), 0},   /* [ {  */
    {0x33, 0, LSFT(0x2E), 0},      /* ; +  */
    {0x34, LSFT(0x33), LSFT(0x25), 0}, /* : *  */
    {0x32, 0x30, LSFT(0x30), 0},   /* ] }  */
    {0x87, 0x31, LSFT(0x2D), 0},   /* ろ: \ _  */
};

/* Plain right Shift and the language keys leave ANSI mode (controls.md, user decision 2026-12-11). */
static bool ansi_exit_key(uint16_t kc)
{
    switch (kc) {
    case 0x00E5: /* right Shift */
    case 0x0035: /* 半角/全角 */
    case 0x0091: /* 英数 */
    case 0x0090: /* かな */
    case 0x008B: /* 無変換 */
    case 0x008A: /* 変換 */
    case 0x0088: /* カタカナ */
        return true;
    default:
        return false;
    }
}

static ik_action ansi_translate(const ik_keys *k, uint16_t kc)
{
    ik_action a = {kc, 0};
    if (!k->ansi || kc > 0xFF)
        return a;
    for (unsigned i = 0; i < sizeof ansi_table / sizeof ansi_table[0]; i++) {
        if (ansi_table[i].jis != kc)
            continue;
        uint16_t out = k->phys_shift ? ansi_table[i].shifted : ansi_table[i].alone;
        if (out == 0xFFFF)
            a.kc = 0;
        else if (out)
            a.kc = out;
        a.lift = k->phys_shift ? ansi_table[i].lift_shifted : 0;
        return a;
    }
    return a;
}

/* ------------------------------------------------------------------------------------------ custom codes */

static void set_flag(uint8_t *flags, unsigned bit, unsigned op) /* op 0 on, 1 off, 2 toggle */
{
    if (op == 0)
        *flags |= (uint8_t)(1u << bit);
    else if (op == 1)
        *flags &= (uint8_t)~(1u << bit);
    else
        *flags ^= (uint8_t)(1u << bit);
}

static void custom_press(ik_keys *k, unsigned i)
{
    if (i >= CK_PADS_ON && i <= CK_PADS_TOGGLE) {
        unsigned op = i - CK_PADS_ON;
        for (unsigned p = 0; p < 4; p++)
            set_flag(&k->pads, p, op);
    } else if (i >= 13 && i <= 24) {
        set_flag(&k->pads, (i - 13) / 3, (i - 13) % 3);
    } else if (i == CK_STICK_FASTER) {
        if (k->stick < 10)
            k->stick++;
    } else if (i == CK_STICK_SLOWER) {
        if (k->stick > 1)
            k->stick--;
    } else if (i >= CK_STICK_1 && i <= CK_STICK_1 + 9) {
        k->stick = (uint8_t)(i - CK_STICK_1 + 1);
    } else if (i >= CK_ACCEL_ON && i <= CK_ACCEL_TOGGLE) {
        k->accel = i == CK_ACCEL_ON ? true : i == CK_ACCEL_OFF ? false : !k->accel;
    } else if (i >= CK_PROFILE_1 && i <= CK_PROFILE_4) {
        k->profile = (uint8_t)(i - CK_PROFILE_1);
        k->ansi = false; /* a profile key also leaves ANSI mode */
    } else if (i == CK_ANSI) {
        k->ansi = !k->ansi;
    } else if (i >= CK_NSCROLL_ON && i <= CK_NSCROLL_TOGGLE) {
        set_flag(&k->natural_scroll, k->profile, i - CK_NSCROLL_ON);
    } else if (i >= CK_NPOINT_ON && i <= CK_NPOINT_TOGGLE) {
        set_flag(&k->natural_point, k->profile, i - CK_NPOINT_ON);
    }
    else if (i <= CK_BATTERY || i == CK_PAIR)
        k->control_req = (uint8_t)(i + 1u); /* carried out by the keyboard task (bluetooth.md "Controls") */
}

/* ------------------------------------------------------------------------------------------------ apply */

/* QMK basic codes 0xA8-0xBE -> HID consumer usages. */
static uint16_t consumer_usage(uint16_t kc)
{
    static const uint16_t map[] = {
        0x00E2, 0x00E9, 0x00EA, 0x00B5, 0x00B6, 0x00B7, 0x00CD, 0x0183, 0x00B8, /* A8-B0 */
        0x018A, 0x0192, 0x0194, 0x0221, 0x0223, 0x0224, 0x0225, 0x0226, 0x0227, /* B1-B9 */
        0x022A, 0x00B3, 0x00B4, 0x006F, 0x0070,                                 /* BA-BE */
    };
    return map[kc - 0x00A8];
}

static void apply_nonkey(ik_keys *k, uint16_t kc, bool down)
{
    if (kc >= 0x00A5 && kc <= 0x00A7) {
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
        count(&k->button_count[kc - 0x00D1], down);
    } else if ((kc & 0xFFE0u) == KC_MO_BASE && (kc & 0x1Fu) < KM_LAYERS) {
        count(&k->layer_count[kc & 0x1Fu], down);
    } else if (kc >= KC_CUSTOM && kc < KC_CUSTOM + CK_COUNT) {
        if (down)
            custom_press(k, kc - KC_CUSTOM);
    }
    /* Mouse movement and wheel keys and everything else: nothing yet. */
}

static bool is_key_usage(uint16_t kc) { return (kc >= 0x0004 && kc <= 0x00A4) || (kc >= 0x00E0 && kc <= 0x00E7); }

/* Modifier changes reach the host in a report of their own, before the key on press and after it on release
 * (macOS reads an NKRO report in usage order, so a Shift sent with its key would arrive after it). */
static void apply(ik_keys *k, ik_action a, bool down)
{
    uint16_t kc = a.kc;
    bool modded = kc >= 0x0100 && kc <= 0x1FFF;
    uint8_t usage = (uint8_t)kc;
    if (!modded && !is_key_usage(kc)) {
        apply_nonkey(k, kc, down);
        return;
    }
    if (down) {
        if (modded)
            mods_update(k, kc, true);
        if (a.lift)
            k->lift_count++;
        if (modded || a.lift)
            snapshot(k);
        usage_update(k, usage, true);
        if (usage == 0xE1 || usage == 0xE5)
            k->phys_shift++;
        snapshot(k);
    } else {
        usage_update(k, usage, false);
        if ((usage == 0xE1 || usage == 0xE5) && k->phys_shift)
            k->phys_shift--;
        snapshot(k);
        if (modded)
            mods_update(k, kc, false);
        if (a.lift && k->lift_count)
            k->lift_count--;
        snapshot(k);
    }
}

void ik_keys_event(ik_keys *k, const ik_keymap profiles[KB_PROFILES], unsigned row, unsigned col, bool pressed)
{
    if (row >= KM_ROWS || col >= KM_COLS)
        return;
    if (pressed) {
        if (k->held[row][col])
            return;
        uint16_t kc = ik_keys_resolve(k, &profiles[k->profile], row, col);
        if (k->ansi && ansi_exit_key(kc))
            k->ansi = false; /* leaves the mode, then does its own job */
        ik_action a = ansi_translate(k, kc);
        k->held[row][col] = 1;
        k->action[row][col] = a;
        apply(k, a, true);
    } else {
        if (!k->held[row][col])
            return;
        k->held[row][col] = 0;
        apply(k, k->action[row][col], false); /* release exactly what the press did */
    }
}

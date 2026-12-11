#include "vial.h"

#include <string.h>

#include "vial_def.h" /* generated: vial_def[], vial_key_mask[] */

/* vial.md "Transport and protocol" */
static const uint8_t keyboard_id[8] = {0xc5, 0xff, 0x30, 0xed, 0x58, 0x20, 0xa5, 0x4b};
#define VIAL_PROTOCOL 6u
#define LAYERS KM_LAYERS

/* Unlock keys: A S D F at (2,1)-(2,4) */
static const uint8_t unlock_keys[8] = {2, 1, 2, 2, 2, 3, 2, 4};

void ik_vial_init(ik_vial *v) { memset(v, 0, sizeof *v); }

bool ik_vial_is_key(unsigned row, unsigned col)
{
    if (row >= KM_ROWS || col >= KM_COLS)
        return false;
    unsigned n = row * KM_COLS + col;
    return (vial_key_mask[n / 8] >> (n % 8)) & 1u;
}

/* ------------------------------------------------------------------------------------------------- gate */

static bool is_unlocked(ik_vial *v, uint64_t now)
{
    if (v->unlocked && now - v->last_write > VIAL_IDLE_LOCK_MS)
        v->unlocked = false;
    return v->unlocked;
}

void ik_vial_tick(ik_vial *v, ik_presence *p, uint64_t now)
{
    if (!p->vial_unlocked_now)
        return;
    v->unlocked = true;
    v->in_progress = false;
    v->last_write = now;
    if (p->vial_critical_now)
        v->critical_until = now + VIAL_CRITICAL_WINDOW_MS;
    p->vial_unlocked_now = p->vial_critical_now = false;
}

static bool try_unlock(ik_vial *v, ik_presence *p, const ik_vial_env *e)
{
    if (is_unlocked(v, e->now))
        return true;
    if (ik_presence_request(p, e->now, PR_VIAL, e->sw1)) { /* SW1 ON */
        v->unlocked = true;
        v->last_write = e->now;
        return true;
    }
    return false;
}

/* Critical VIA codes: layer keys and QK_BOOT ranges, custom codes, Power, system power/sleep/wake. */
static bool critical_code(uint16_t kc)
{
    return (kc >= 0x4000 && kc <= 0x5FFF) || (kc >= 0x7000 && kc <= 0x7FFF) || kc == 0x0066 ||
           (kc >= 0x00A5 && kc <= 0x00A7);
}

static uint16_t be16(const uint8_t *p) { return (uint16_t)(p[0] << 8 | p[1]); }

static bool entry_of(unsigned n, unsigned *l, unsigned *r, unsigned *c)
{
    *l = n / VIAL_ENTRIES_PER_LAYER;
    *r = (n % VIAL_ENTRIES_PER_LAYER) / KM_COLS;
    *c = n % KM_COLS;
    return *l < LAYERS;
}

static bool is_write(const uint8_t *q)
{
    switch (q[0]) {
    case 0x03: case 0x05: case 0x06: case 0x07: case 0x09: case 0x0A: case 0x0B:
    case 0x0F: case 0x10: case 0x13: case 0x15:
        return true;
    case 0xFE:
        return q[1] == 0x04 || q[1] == 0x0B || q[1] == 0x0C || (q[1] == 0x0D && q[2] >= 2 && !(q[2] & 1u));
    default:
        return false;
    }
}

static bool is_critical(const uint8_t *q, const ik_vial_env *e)
{
    const ik_keymap *km = &e->profiles[e->active];
    switch (q[0]) {
    case 0x06: case 0x0A: case 0x0B:
        return true;
    case 0x05:
        if (q[1] >= LAYERS || !ik_vial_is_key(q[2], q[3]))
            return false;
        return critical_code(be16(q + 4)) || critical_code((*km)[q[1]][q[2]][q[3]]);
    case 0x13: {
        unsigned size = q[3] > 28 ? 28 : q[3], first = be16(q + 1) / 2u;
        for (unsigned i = 0; i < size / 2u; i++) {
            unsigned l, r, c;
            if (!entry_of(first + i, &l, &r, &c) || !ik_vial_is_key(r, c))
                continue;
            if (critical_code(be16(q + 4 + 2 * i)) || critical_code((*km)[l][r][c]))
                return true;
        }
        return false;
    }
    default:
        return false;
    }
}

/* ---------------------------------------------------------------------------------------------- commands */

static void put32be(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24), p[1] = (uint8_t)(v >> 16), p[2] = (uint8_t)(v >> 8), p[3] = (uint8_t)v; }
static void put32le(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v, p[1] = (uint8_t)(v >> 8), p[2] = (uint8_t)(v >> 16), p[3] = (uint8_t)(v >> 24); }

static void set_entry(ik_vial *v, const ik_vial_env *e, unsigned l, unsigned r, unsigned c, uint16_t kc)
{
    ik_keymap *km = &e->profiles[e->active];
    if (l >= LAYERS || !ik_vial_is_key(r, c) || (*km)[l][r][c] == kc)
        return;
    (*km)[l][r][c] = kc;
    v->changed |= (uint8_t)(1u << e->active);
}

static void vial_command(ik_vial *v, const ik_vial_env *e, const uint8_t *q, uint8_t *o)
{
    const ik_keymap *km = &e->profiles[e->active];
    switch (q[1]) {
    case 0x00: /* keyboard id */
        put32le(o, VIAL_PROTOCOL);
        memcpy(o + 4, keyboard_id, 8);
        break;
    case 0x01: /* definition size */
        put32le(o, VIAL_DEF_SIZE);
        break;
    case 0x02: { /* definition page */
        uint32_t start = (uint32_t)(q[2] | q[3] << 8) * VIAL_REPORT;
        memset(o, 0xFF, VIAL_REPORT);
        for (unsigned i = 0; i < VIAL_REPORT && start + i < VIAL_DEF_SIZE; i++)
            o[i] = vial_def[start + i];
        break;
    }
    case 0x03: /* get encoder: none */
        o[0] = 0x00, o[1] = 0x01, o[2] = 0x00, o[3] = 0x01;
        break;
    case 0x04: /* set encoder: nothing */
        break;
    case 0x0D: /* dynamic entries: none of any kind */
        if (q[2] == 0)
            memset(o, 0, VIAL_REPORT);
        else
            memset(o, 0xFF, VIAL_REPORT);
        break;
    default: /* QMK settings and anything else */
        memset(o, 0xFF, VIAL_REPORT);
        break;
    }
    (void)v, (void)km;
}

static bool command(ik_vial *v, const ik_vial_env *e, const uint8_t *q, uint8_t *o)
{
    const ik_keymap *km = &e->profiles[e->active];
    switch (q[0]) {
    case 0x01:
        o[1] = 0x00, o[2] = 0x09; /* VIA protocol 9 */
        break;
    case 0x02:
        switch (q[1]) {
        case 0x01: put32be(o + 2, (uint32_t)e->now); break;
        case 0x02: put32be(o + 2, 0); break; /* no layout options */
        case 0x04: put32be(o + 2, e->firmware_version); break;
        default: o[0] = 0xFF; break;
        }
        break;
    case 0x03:
        if (q[1] == 0x02)
            put32be(o + 2, 0);
        else
            o[0] = 0xFF;
        break;
    case 0x04:
        if (q[1] < LAYERS && q[2] < KM_ROWS && q[3] < KM_COLS) {
            uint16_t kc = (*km)[q[1]][q[2]][q[3]];
            o[4] = (uint8_t)(kc >> 8), o[5] = (uint8_t)kc;
        } else {
            o[4] = 0x00, o[5] = 0x01;
        }
        break;
    case 0x05:
        if (q[2] < KM_ROWS && q[3] < KM_COLS)
            set_entry(v, e, q[1], q[2], q[3], be16(q + 4));
        break;
    case 0x06: /* dynamic keymap reset: the active profile back to its built-in default */
    case 0x0A: /* EEPROM reset: every profile back to its built-in default */
        for (unsigned p = 0; p < 4; p++) {
            if (q[0] == 0x06 && p != e->active)
                continue;
            if (memcmp(e->profiles[p], e->defaults[p], sizeof(ik_keymap)) != 0) {
                memcpy(e->profiles[p], e->defaults[p], sizeof(ik_keymap));
                v->changed |= (uint8_t)(1u << p);
            }
        }
        break;
    case 0x0B:
        v->bootloader = true;
        return false; /* no reply: the keyboard resets into PFU's updater */
    case 0x0C: /* macros: none yet */
        o[1] = 0;
        break;
    case 0x0D:
        o[1] = 0, o[2] = 0;
        break;
    case 0x0E: case 0x0F: case 0x10: case 0x15:
        break; /* echo */
    case 0x11:
        o[1] = LAYERS;
        break;
    case 0x12: case 0x13: {
        unsigned size = q[3] > 28 ? 28 : q[3], first = be16(q + 1) / 2u;
        for (unsigned i = 0; i < size / 2u; i++) {
            unsigned l, r, c;
            bool in = entry_of(first + i, &l, &r, &c);
            if (q[0] == 0x12) {
                uint16_t kc = in ? (*km)[l][r][c] : 0x0001;
                o[4 + 2 * i] = (uint8_t)(kc >> 8), o[5 + 2 * i] = (uint8_t)kc;
            } else if (in) {
                set_entry(v, e, l, r, c, be16(q + 4 + 2 * i));
            }
        }
        break;
    }
    case 0x14:
        o[4] = 0x00, o[5] = 0x01;
        break;
    case 0xFE:
        vial_command(v, e, q, o);
        break;
    default:
        o[0] = 0xFF;
        break;
    }
    return true;
}

bool ik_vial_request(ik_vial *v, ik_presence *p, const ik_vial_env *e, const uint8_t q[VIAL_REPORT],
                     uint8_t o[VIAL_REPORT])
{
    /* 1. switch-matrix query: refused (no key logging over raw HID) */
    if (q[0] == 0x02 && q[1] == 0x03) {
        memset(o, 0, VIAL_REPORT);
        o[0] = 0xFF;
        return true;
    }
    /* 2. unlock commands */
    if (q[0] == 0xFE && q[1] >= 0x05 && q[1] <= 0x08) {
        memset(o, 0xFF, VIAL_REPORT);
        if (q[1] == 0x08) {
            v->unlocked = v->in_progress = false;
            return true;
        }
        if (q[1] == 0x06)
            v->in_progress = !try_unlock(v, p, e);
        if (q[1] == 0x07 && v->in_progress)
            v->in_progress = !try_unlock(v, p, e);
        o[0] = is_unlocked(v, e->now), o[1] = v->in_progress;
        if (q[1] == 0x05) {
            memcpy(o + 2, unlock_keys, sizeof unlock_keys);
            uint32_t left = v->unlocked ? (uint32_t)((VIAL_IDLE_LOCK_MS - (e->now - v->last_write)) / 1000u) : 0;
            o[29] = (uint8_t)(left >> 8), o[31] = (uint8_t)left;
        }
        if (q[1] == 0x07) {
            uint64_t held = p->chord_since ? e->now - p->chord_since : 0;
            if (held > PRESENCE_HOLD_MS)
                held = PRESENCE_HOLD_MS;
            o[2] = v->in_progress ? (uint8_t)(50u - held * 50u / PRESENCE_HOLD_MS) : 0;
        }
        return true;
    }
    memcpy(o, q, VIAL_REPORT); /* the reply starts as the request */
    if (is_write(q)) {
        /* 3. critical write outside the window: needs a fresh chord */
        if (is_critical(q, e) && e->now >= v->critical_until) {
            if (!ik_presence_request(p, e->now, PR_VIAL_CRITICAL, e->sw1)) {
                o[0] = 0xFF;
                return true;
            }
            v->critical_until = e->now + VIAL_CRITICAL_WINDOW_MS; /* SW1 ON */
        }
        /* 4. any write: Vial must be unlocked */
        if (!try_unlock(v, p, e)) {
            o[0] = 0xFF;
            return true;
        }
        v->last_write = e->now;
    }
    return command(v, e, q, o);
}

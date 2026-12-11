/*
 * Profile storage in the EEPROM's blank area (user decision 2026-12-11; keymap.md "Storage", eeprom.md): stock's
 * four settings blocks are never touched. Each profile has two slots (A/B); a save writes the older slot's data,
 * then its header, so the previous copy stays valid until the new one is complete. Portable over ee_read/ee_write.
 *
 * Slot s (profile s / 2) at IK_STORE_BASE + s * IK_SLOT_SIZE:
 *   +0  "IKP1"   +4 profile   +5 format (1)   +6 0 0   +8 generation (u32 LE)   +12 CRC-32 of the data (u32 LE)
 *   +16 data: 4 layers x 8 rows x 15 columns x 2 bytes, big-endian Vial keycodes (960 bytes)
 */
#ifndef IK_STORAGE_H
#define IK_STORAGE_H

#include <stdbool.h>
#include <stdint.h>

#include "keymap.h"

#define IK_STORE_BASE 0x3C10u
#define IK_SLOT_HEADER 16u
#define IK_SLOT_DATA (KM_LAYERS * KM_ROWS * KM_COLS * 2u) /* 960 */
#define IK_SLOT_SIZE (IK_SLOT_HEADER + IK_SLOT_DATA)        /* 976 */
#define IK_STORE_END (IK_STORE_BASE + 8u * IK_SLOT_SIZE)    /* 0x5A90, below 0x7F58 */
#define IK_WRITE_CHUNK 16u                                  /* never crossing a 16-byte boundary */

/* Provided by the system: 0 = ok. ee_write is only called when writes are enabled. */
int ee_read(uint16_t addr, uint8_t *buf, unsigned n);
int ee_write(uint16_t addr, const uint8_t *buf, unsigned n);

typedef struct {
    bool valid[4];       /* profile p has a stored copy */
    uint8_t slot[4];     /* its newest slot (0 or 1) */
    uint32_t gen[4];
    bool load_error;     /* the EEPROM could not be read */
} ik_store;

/* Loads every profile that has a valid stored copy over the given keymaps (others keep their defaults). */
void ik_store_load(ik_store *s, ik_keymap profiles[4]);

/* Saves one profile into its older slot. 0 = saved and verified; -1 = write or verify failed (the previous copy
 * remains valid). */
int ik_store_save(ik_store *s, unsigned profile, const ik_keymap *km);

/*
 * Control settings record, 16 bytes at IK_SETTINGS_ADDR (controls.md "Persistence", keymap.md "Storage"):
 *   +0 "IKS1"  +4 pad flags (bits 0-3)  +5 stick level (1-10)  +6 acceleration (0/1)
 *   +7 natural scrolling, bit p = profile p+1  +8 natural pointing, bit p = profile p+1  +9..+14 zero
 *   +15 8-bit sum of bytes 0-14
 * One 16-byte aligned chunk, so one EEPROM page write.
 */
#define IK_SETTINGS_ADDR 0x3C00u
#define IK_SETTINGS_LEN 16u

typedef struct {
    uint8_t pads;           /* bit 0 SL, 1 FL, 2 FR, 3 SR */
    uint8_t stick;          /* 1-10 */
    bool accel;
    uint8_t natural_scroll; /* bit p: profile p */
    uint8_t natural_point;  /* bit p: profile p */
} ik_settings;

/* 0 = loaded into *out; 1 = missing or bad record (out untouched); -1 = the EEPROM could not be read. */
int ik_settings_load(ik_settings *out);
/* 0 = written and read back equal; -1 = failed. */
int ik_settings_save(const ik_settings *in);

#endif

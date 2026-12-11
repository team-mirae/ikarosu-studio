/* docs/spec/vial.md test vectors and ikarosu's unlock sequence (adapted), the presence chord, and the profile
 * storage against a simulated EEPROM. */
#include "../common/crc32.h"
#include "../firmware/keyboard/keys.h"
#include "../firmware/keyboard/presence.h"
#include "../firmware/keyboard/storage.h"
#include "../firmware/vial/vial.h"
#include "check.h"

#include <stdlib.h>

/* ---- simulated EEPROM (32 KiB) ---- */
static uint8_t ee[32768];
static int ee_fail_after = -1; /* writes allowed before a simulated power cut, -1 = never */
static unsigned ee_writes;

int ee_read(uint16_t a, uint8_t *b, unsigned n)
{
    for (unsigned i = 0; i < n; i++)
        b[i] = ee[(a + i) & 0x7FFF];
    return 0;
}

int ee_write(uint16_t a, const uint8_t *b, unsigned n)
{
    CHECK(n <= IK_WRITE_CHUNK && (a % IK_WRITE_CHUNK) + n <= IK_WRITE_CHUNK); /* never crosses 16 bytes */
    CHECK(a >= IK_SETTINGS_ADDR && a + n <= IK_STORE_END);                    /* never outside our area */
    if (ee_fail_after >= 0 && (int)ee_writes >= ee_fail_after)
        return -1;
    ee_writes++;
    for (unsigned i = 0; i < n; i++)
        ee[a + i] = b[i];
    return 0;
}

static ik_keymap P[4], D[4];
static ik_vial V;
static ik_presence PR;
static ik_vial_env E;

static void req(const char *hex, uint8_t o[32])
{
    uint8_t q[32] = {0};
    unhex(hex, q);
    memset(o, 0xAA, 32);
    bool replied = ik_vial_request(&V, &PR, &E, q, o);
    if (!replied)
        memset(o, 0xEE, 32);
}

static void reset_state(bool sw1)
{
    ik_profiles_default(P);
    ik_profiles_default(D);
    ik_vial_init(&V);
    ik_presence_init(&PR);
    E = (ik_vial_env){.now = 1000, .sw1 = sw1, .profiles = P, .defaults = D, .active = 0, .firmware_version = 1};
}

static void vectors(void)
{
    uint8_t o[32], w[32];
    reset_state(false);
    /* vial.md vector 3 */
    req("01", o);
    CHECK(o[0] == 0x01 && o[1] == 0x00 && o[2] == 0x09);
    req("fe 00", o);
    unhex("06 00 00 00 c5 ff 30 ed 58 20 a5 4b", w);
    CHECK_MEM(o, w, 12);
    req("11", o);
    CHECK(o[0] == 0x11 && o[1] == 4);
    /* vector 4: layer 0 row 4 col 0 = MO(1) */
    req("04 00 04 00", o);
    CHECK(o[4] == 0x52 && o[5] == 0x21);
    /* the definition: size, first page is LZMA alone (5D 00 00 80 00 ...), pages past the end are FF */
    req("fe 01", o);
    uint32_t size = o[0] | o[1] << 8 | o[2] << 16 | (uint32_t)o[3] << 24;
    CHECK(size > 500 && size < 4096);
    req("fe 02 00 00", o);
    CHECK(o[0] == 0x5D && o[1] == 0x00 && o[2] == 0x00);
    req("fe 02 ff 00", o);
    for (int i = 0; i < 32; i++)
        CHECK(o[i] == 0xFF);
    /* get buffer: 14 keycodes of layer 0 row 0 */
    req("12 00 00 1c", o);
    CHECK(o[4] == 0x00 && o[5] == 0x29 && o[6] == 0x00 && o[7] == 0x1e);
    /* layer 1 row 0 starts at entry 120 = byte 240 */
    req("12 00 f0 04", o);
    CHECK(o[4] == 0x00 && o[5] == 0x66); /* Fn+Esc: keyboard Power, as ikarosu */
    /* switch matrix refused */
    req("02 03", o);
    CHECK(o[0] == 0xFF && o[1] == 0x00);
    /* uptime, layer >= 4, unknown */
    E.now = 1234;
    req("02 01", o);
    CHECK(o[2] == 0 && o[3] == 0 && o[4] == 0x04 && o[5] == 0xD2);
    req("04 04 00 00", o);
    CHECK(o[4] == 0x00 && o[5] == 0x01);
    req("20 01 02", o);
    CHECK(o[0] == 0xFF && o[1] == 0x01 && o[2] == 0x02);
    req("fe 0d 00", o);
    for (int i = 0; i < 32; i++)
        CHECK(o[i] == 0);
}

static void gate(void)
{
    uint8_t o[32];
    reset_state(false);
    /* vector 5: locked, SW1 OFF: set keycode refused, keymap unchanged; bootloader jump refused */
    req("fe 05", o);
    CHECK(o[0] == 0 && o[1] == 0 && o[2] == 2 && o[3] == 1 && o[8] == 2 && o[9] == 4 && o[29] == 0 && o[31] == 0);
    req("05 00 02 05 00 05", o); /* G = B */
    CHECK(o[0] == 0xFF && P[0][0][2][5] == 0x000A);
    CHECK(ik_presence_pending(&PR, E.now));
    req("0b", o);
    CHECK(o[0] == 0xFF && !V.bootloader);
    /* that critical request conflicts with the pending Vial request: both refused for 15 s */
    CHECK(ik_presence_conflict(&PR, E.now));
    E.now += 15001;
    /* unlock start, poll without chord, chord held 1 s, then > 2 s */
    req("fe 06", o);
    CHECK(o[0] == 0 && o[1] == 1);
    req("fe 07", o);
    CHECK(o[0] == 0 && o[1] == 1 && o[2] == 50);
    ik_presence_update(&PR, E.now, true);
    E.now += 1000;
    ik_presence_update(&PR, E.now, true);
    req("fe 07", o);
    CHECK(o[1] == 1 && o[2] == 25);
    E.now += 1100;
    ik_presence_update(&PR, E.now, true);
    ik_vial_tick(&V, &PR, E.now);
    req("fe 07", o);
    CHECK(o[0] == 1 && o[1] == 0 && o[2] == 0);
    ik_presence_update(&PR, E.now, false);
    req("fe 05", o);
    CHECK(o[0] == 1 && o[29] == 0x02 && o[31] == 0x58); /* 600 s */
    /* unlocked: a plain write goes through and reads back */
    req("05 00 02 05 00 05", o);
    CHECK(o[0] == 0x05 && P[0][0][2][5] == 0x0005);
    CHECK(V.changed == 0x01);
    req("04 00 02 05", o);
    CHECK(o[5] == 0x05);
    /* a non-key position takes no write, reads back as stored */
    req("05 00 00 0d 00 04", o);
    CHECK(P[0][0][0][13] == 0x004c);
    /* critical: new code MO(1) refused without a fresh chord; old code critical too */
    req("05 00 02 05 52 21", o);
    CHECK(o[0] == 0xFF && P[0][0][2][5] == 0x0005);
    req("05 00 04 00 00 04", o); /* Fn (MO) -> A */
    CHECK(o[0] == 0xFF && P[0][0][4][0] == 0x5221);
    /* fresh chord for the pending critical request opens a 10 s window */
    ik_presence_update(&PR, E.now, true);
    E.now += 2100;
    ik_presence_update(&PR, E.now, true);
    ik_vial_tick(&V, &PR, E.now);
    ik_presence_update(&PR, E.now, false);
    req("05 00 02 05 52 21", o);
    CHECK(o[0] == 0x05 && P[0][0][2][5] == 0x5221);
    req("05 00 02 05 52 61", o); /* TG(1) */
    CHECK(o[0] == 0x05);
    E.now += 10001;
    req("05 00 02 05 00 04", o); /* old code TG(1) critical, window closed */
    CHECK(o[0] == 0xFF);
    /* lock */
    req("fe 08", o);
    CHECK(o[0] == 0xFF);
    req("fe 05", o);
    CHECK(o[0] == 0);
    /* idle lock after 10 minutes */
    V.unlocked = true;
    V.last_write = E.now;
    E.now += 600001;
    req("fe 05", o);
    CHECK(o[0] == 0);
}

static void sw1(void)
{
    uint8_t o[32];
    /* vector 6: SW1 ON, the same requests go through without the chord */
    reset_state(true);
    req("05 00 02 05 00 05", o);
    CHECK(o[0] == 0x05 && P[0][0][2][5] == 0x0005);
    req("05 00 02 05 52 21", o);
    CHECK(o[0] == 0x05 && P[0][0][2][5] == 0x5221);
    req("0b 02", o);
    CHECK(o[0] == 0xEE && V.bootloader); /* no reply: resets into the updater */
    /* keymap reset (0x06): active profile back to default; EEPROM reset (0x0A): all */
    V.changed = 0;
    E.active = 1;
    P[1][0][0][1] = 0x0004;
    P[2][0][0][1] = 0x0004;
    req("06", o);
    CHECK(P[1][0][0][1] == D[1][0][0][1] && P[2][0][0][1] == 0x0004 && V.changed == 0x02);
    req("0a", o);
    CHECK(P[2][0][0][1] == D[2][0][0][1] && (V.changed & 0x05) == 0x05);
    /* set buffer edits the active profile only */
    E.active = 3;
    req("13 00 02 02 00 1e", o); /* entry 1 = layer 0 (0,1) */
    CHECK(P[3][0][0][1] == 0x001e);
}

static void presence(void)
{
    ik_presence p;
    ik_presence_init(&p);
    /* tide pairing: refused, chord 2 s grants, the retry goes through once */
    CHECK(!ik_presence_request(&p, 100, PR_TIDE_PAIR, false));
    ik_presence_update(&p, 200, true);
    ik_presence_update(&p, 2199, true);
    CHECK(!ik_presence_granted(&p, 2199));
    ik_presence_update(&p, 2200, true);
    CHECK(ik_presence_granted(&p, 2200));
    CHECK(ik_presence_request(&p, 2300, PR_TIDE_PAIR, false));
    CHECK(!ik_presence_request(&p, 2400, PR_TIDE_PAIR, false)); /* once */
    /* pending expires after 15 s */
    ik_presence_init(&p);
    ik_presence_request(&p, 0, PR_TIDE_PAIR, false);
    CHECK(ik_presence_pending(&p, 14999) && !ik_presence_pending(&p, 15000));
    /* grant valid 10 s */
    ik_presence_init(&p);
    ik_presence_request(&p, 0, PR_TIDE_PAIR, false);
    ik_presence_update(&p, 0, true);
    ik_presence_update(&p, 2000, true);
    CHECK(!ik_presence_request(&p, 12001, PR_TIDE_PAIR, false));
    /* a different request while one is pending: conflict, chord does nothing */
    ik_presence_init(&p);
    ik_presence_request(&p, 0, PR_TIDE_PAIR, false);
    CHECK(!ik_presence_request(&p, 10, PR_TIDE_UNPAIR_ALL, false));
    CHECK(ik_presence_conflict(&p, 10) && !ik_presence_pending(&p, 10));
    ik_presence_update(&p, 20, true);
    ik_presence_update(&p, 3000, true);
    CHECK(!ik_presence_granted(&p, 3000));
    CHECK(!ik_presence_request(&p, 15009, PR_TIDE_PAIR, false));
    CHECK(!ik_presence_conflict(&p, 15010));
    /* SW1 ON grants everything at once */
    ik_presence_init(&p);
    CHECK(ik_presence_request(&p, 0, PR_TIDE_UNPAIR_ALL, true));
}

static void storage(void)
{
    ik_store s;
    ik_keymap km[4], defaults[4];
    /* layout: inside the blank area, below the factory block */
    CHECK_EQ_U(IK_SLOT_SIZE, 976);
    CHECK(IK_STORE_END <= 0x7F58);
    CHECK(IK_STORE_BASE >= 0x3C10);
    /* blank EEPROM: nothing loads, defaults stay */
    memset(ee, 0, sizeof ee);
    ik_profiles_default(km);
    ik_profiles_default(defaults);
    ik_store_load(&s, km);
    CHECK(!s.valid[0] && !s.valid[3] && memcmp(km, defaults, sizeof km) == 0);
    /* save profile 2, reload into fresh defaults */
    km[1][0][0][1] = 0x0004;
    CHECK(ik_store_save(&s, 1, &km[1]) == 0);
    CHECK(s.valid[1] && s.gen[1] == 1 && s.slot[1] == 0);
    ik_keymap fresh[4];
    ik_profiles_default(fresh);
    ik_store st;
    ik_store_load(&st, fresh);
    CHECK(st.valid[1] && fresh[1][0][0][1] == 0x0004 && fresh[0][0][0][1] == defaults[0][0][0][1]);
    /* the second save goes to the other slot with the next generation; load picks it */
    km[1][0][0][2] = 0x0005;
    CHECK(ik_store_save(&s, 1, &km[1]) == 0 && s.slot[1] == 1 && s.gen[1] == 2);
    ik_profiles_default(fresh);
    ik_store_load(&st, fresh);
    CHECK(fresh[1][0][0][2] == 0x0005 && st.slot[1] == 1);
    /* a save cut off part-way leaves the previous copy in charge */
    km[1][0][0][3] = 0x0006;
    ee_writes = 0;
    ee_fail_after = 20;
    CHECK(ik_store_save(&s, 1, &km[1]) != 0);
    ee_fail_after = -1;
    ik_profiles_default(fresh);
    ik_store_load(&st, fresh);
    CHECK(fresh[1][0][0][2] == 0x0005 && fresh[1][0][0][3] == defaults[1][0][0][3] && st.gen[1] == 2);
    /* a complete save after the cut-off one: slot 0 now holds generation 3, slot 1 generation 2 */
    CHECK(ik_store_save(&s, 1, &km[1]) == 0 && s.slot[1] == 0 && s.gen[1] == 3);
    /* a flipped data byte in the newest slot fails its CRC: the older copy (generation 2) loads instead */
    ee[IK_STORE_BASE + (2 * 1 + 0) * IK_SLOT_SIZE + IK_SLOT_HEADER + 5] ^= 1;
    ik_profiles_default(fresh);
    ik_store_load(&st, fresh);
    CHECK(st.valid[1] && st.slot[1] == 1 && st.gen[1] == 2 && fresh[1][0][0][2] == 0x0005 &&
          fresh[1][0][0][3] == defaults[1][0][0][3]);
    /* stock's blocks (0x0000-0x3BFF) and the factory block are never written */
    for (unsigned a = 0; a < IK_STORE_BASE; a++)
        CHECK(ee[a] == 0);
}

static void settings(void)
{
    ik_settings in = {0x0B, 7, false, 0x05, 0x02}, out = {0};
    memset(ee, 0, sizeof ee);
    /* blank: missing, no write */
    CHECK(ik_settings_load(&out) == 1 && out.stick == 0);
    CHECK(ik_settings_save(&in) == 0);
    CHECK(memcmp(&ee[IK_SETTINGS_ADDR], "IKS1", 4) == 0);
    CHECK(ee[IK_SETTINGS_ADDR + 7] == 0x05 && ee[IK_SETTINGS_ADDR + 8] == 0x02);
    CHECK(ik_settings_load(&out) == 0);
    CHECK(out.pads == 0x0B && out.stick == 7 && !out.accel && out.natural_scroll == 0x05 && out.natural_point == 0x02);
    /* a bad sum or an out-of-range field is a missing record */
    ee[IK_SETTINGS_ADDR + 15] ^= 1;
    CHECK(ik_settings_load(&out) == 1);
    in.stick = 10;
    CHECK(ik_settings_save(&in) == 0 && ik_settings_load(&out) == 0 && out.stick == 10);
    ee[IK_SETTINGS_ADDR + 5] = 11, ee[IK_SETTINGS_ADDR + 15]++;
    CHECK(ik_settings_load(&out) == 1);
    /* nothing outside the record */
    for (unsigned a = 0; a < sizeof ee; a++)
        if (a < IK_SETTINGS_ADDR || a >= IK_SETTINGS_ADDR + IK_SETTINGS_LEN)
            CHECK(ee[a] == 0);
}

int main(void)
{
    settings();
    vectors();
    gate();
    sw1();
    presence();
    storage();
    TEST_DONE("test_vial");
}

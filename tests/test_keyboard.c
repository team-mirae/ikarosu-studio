/* Test vectors of docs/spec/matrix.md and keymap.md, and the key-processing behaviour recorded in DECISIONS.md. */
#include "../firmware/keyboard/debounce.h"
#include "../firmware/keyboard/keymap.h"
#include "../firmware/keyboard/keys.h"
#include "../firmware/keyboard/leds.h"
#include "check.h"

#include <stdlib.h>

static const ik_keymap *KM = &ik_default_keymap;
static ik_keymap P[KB_PROFILES];

static void boot_of(const ik_keys *k, uint8_t b[KB_BOOT_REPORT_LEN])
{
    uint8_t n[KB_NKRO_REPORT_LEN];
    ik_keys_nkro_report(k, n);
    ik_boot_from_nkro(n, b);
}

static void debounce_vectors(void)
{
    /* matrix.md vector 1: 0 0 1 0 1 1 1 1 1 1 1 1 -> press accepted at sample 8 */
    ik_debounce d;
    memset(&d, 0, sizeof d);
    const int s[] = {0, 0, 1, 0, 1, 1, 1, 1, 1, 1, 1, 1};
    int accepted_at = -1;
    for (int i = 0; i < 12; i++) {
        uint16_t raw[DB_ROWS] = {0};
        raw[2] = s[i] ? (1u << 3) : 0;
        if (ik_debounce_step(&d, raw) && accepted_at < 0)
            accepted_at = i;
    }
    CHECK_EQ_U(accepted_at, 8);
    CHECK(d.state[2] == (1u << 3));
    /* 1 1 0 1 1 1 while pressed -> no release */
    const int t[] = {1, 1, 0, 1, 1, 1};
    for (int i = 0; i < 6; i++) {
        uint16_t raw[DB_ROWS] = {0};
        raw[2] = t[i] ? (1u << 3) : 0;
        CHECK(ik_debounce_step(&d, raw) == 0);
    }
    CHECK(d.state[2] == (1u << 3));
    /* release needs 5 scans as well; other positions are independent */
    for (int i = 0; i < 4; i++) {
        uint16_t raw[DB_ROWS] = {0};
        raw[0] = 1;
        CHECK(ik_debounce_step(&d, raw) == 0);
    }
    uint16_t raw[DB_ROWS] = {0};
    raw[0] = 1;
    CHECK(ik_debounce_step(&d, raw) == 1);
    CHECK(d.state[2] == 0 && d.state[0] == 1);
}

static void virtual_positions(void)
{
    /* matrix.md vector 2 and the DIP switches */
    CHECK(!ik_keys_scan_position_is_key(6, 11));
    CHECK(!ik_keys_scan_position_is_key(6, 12));
    CHECK(!ik_keys_scan_position_is_key(5, 11));
    CHECK(!ik_keys_scan_position_is_key(5, 12));
    for (unsigned c = 0; c <= 5; c++)
        CHECK(!ik_keys_scan_position_is_key(6, c));
    CHECK(!ik_keys_scan_position_is_key(7, 3));
    CHECK(ik_keys_scan_position_is_key(0, 0));
    CHECK(ik_keys_scan_position_is_key(5, 5));
    CHECK(ik_keys_scan_position_is_key(4, 10));
}

/* The firmware's table must equal the four tables in docs/spec/keymap.md. */
static void keymap_matches_spec(void)
{
    FILE *f = fopen("../docs/spec/keymap.md", "r");
    CHECK(f != NULL);
    if (!f)
        return;
    char line[512];
    int layer = -1, rows_seen = 0, entries = 0;
    while (fgets(line, sizeof line, f)) {
        if (strncmp(line, "Layer ", 6) == 0 && line[6] >= '0' && line[6] <= '3')
            layer = line[6] - '0';
        if (layer < 0 || line[0] != 'r' || line[1] < '0' || line[1] > '7' || line[2] != ' ')
            continue;
        int r = line[1] - '0';
        char *p = line + 2;
        for (int c = 0; c < 15; c++) {
            unsigned long v = strtoul(p, &p, 16);
            CHECK_EQ_U((*KM)[layer][r][c], v);
            entries++;
        }
        rows_seen++;
    }
    fclose(f);
    CHECK_EQ_U(rows_seen, 32);
    CHECK_EQ_U(entries, 480);
}

static void keymap_vectors(void)
{
    ik_keys k;
    ik_keys_init(&k);
    /* keymap.md vector 1 */
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 0, 0), 0x0029);
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 4, 0), 0x5221);
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 4, 10), 0x5221);
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 5, 5), 0x5222);
    CHECK_EQ_U((*KM)[0][7][11], 0x00D9);
    /* vector 2: translation */
    CHECK_EQ_U(ik_keycode_from_stock(0x5103), 0x5223);
    CHECK_EQ_U(ik_keycode_from_stock(0x00F4), 0x00D1);
    CHECK_EQ_U(ik_keycode_from_stock(0x00FB), 0x00DB);
    CHECK_EQ_U(ik_keycode_from_stock(0x0450), 0x0450);
    CHECK_EQ_U(ik_keycode_from_stock(0x5FA4), 0x0000);
    CHECK_EQ_U(ik_keycode_from_stock(0x5FC0), 0x7E00);
    CHECK_EQ_U(ik_keycode_from_stock(0x5FE8), 0x7E28);
    CHECK_EQ_U(ik_keycode_from_stock(0x00F0), 0x00CD);
    CHECK_EQ_U(ik_keycode_from_stock(0x00F8), 0x00D5);
    CHECK_EQ_U(ik_keycode_from_stock(0x00FC), 0x00DC);
    CHECK_EQ_U(ik_keycode_from_stock(0x2000), 0x0000);
    /* vector 3: middle thumb held -> layer 2, A is transparent -> 0x0004 */
    ik_keys_event(&k, P, 5, 5, true);
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 2, 1), 0x0004);
    ik_keys_event(&k, P, 5, 5, false);
    /* vector 4: (5,6) on every layer -> right button */
    for (int l = 0; l < 4; l++) {
        uint16_t kc = (*KM)[l][5][6];
        CHECK(kc == 0x00D2 || (kc == 0x0001 && (*KM)[0][5][6] == 0x00D2));
    }
    /* vector 5: Fn+Ctrl+2 */
    ik_keys_event(&k, P, 4, 0, true); /* Fn */
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 2, 0), 0x5223);
    ik_keys_event(&k, P, 2, 0, true); /* Ctrl on layer 1 = MO(3) */
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 0, 2), 0x7E02);
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 1, 1), 0x7E28); /* Fn+Ctrl+Q */
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 1, 2), 0x001A); /* Fn+Ctrl+W -> W */
    ik_keys_event(&k, P, 2, 0, false);
    ik_keys_event(&k, P, 4, 0, false);
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 0, 2), 0x001F);
}

static int bit(const uint8_t *rep, unsigned usage) { return (rep[1 + usage / 8] >> (usage % 8)) & 1; }

static void reports(void)
{
    ik_keys k;
    uint8_t r[KB_NKRO_REPORT_LEN], b[KB_BOOT_REPORT_LEN];
    ik_keys_init(&k);

    /* A, then Shift+A */
    ik_keys_event(&k, P, 2, 1, true);
    ik_keys_nkro_report(&k, r);
    CHECK(bit(r, 0x04) && r[0] == 0);
    ik_keys_event(&k, P, 3, 0, true);
    ik_keys_nkro_report(&k, r);
    CHECK(r[0] == 0x02 && bit(r, 0x04));
    boot_of(&k, b);
    const uint8_t want_b[8] = {0x02, 0, 0x04, 0, 0, 0, 0, 0};
    CHECK_MEM(b, want_b, 8);
    ik_keys_event(&k, P, 3, 0, false);
    ik_keys_event(&k, P, 2, 1, false);
    ik_keys_nkro_report(&k, r);
    const uint8_t zero[KB_NKRO_REPORT_LEN] = {0};
    CHECK_MEM(r, zero, sizeof zero);

    /* JIS keys: International1-3 and LANG1/2 fit the bitmap */
    ik_keys_event(&k, P, 3, 11, true); /* ろ 0x87 */
    ik_keys_event(&k, P, 1, 14, true); /* ¥ 0x89 */
    ik_keys_event(&k, P, 4, 4, true);  /* 英数 0x91 */
    ik_keys_event(&k, P, 4, 6, true);  /* かな 0x90 */
    ik_keys_nkro_report(&k, r);
    CHECK(bit(r, 0x87) && bit(r, 0x89) && bit(r, 0x91) && bit(r, 0x90));
    ik_keys_event(&k, P, 3, 11, false);
    ik_keys_event(&k, P, 1, 14, false);
    ik_keys_event(&k, P, 4, 4, false);
    ik_keys_event(&k, P, 4, 6, false);

    /* NKRO: every letter row held, boot report shows rollover */
    int held = 0;
    for (unsigned c = 1; c <= 10; c++, held++)
        ik_keys_event(&k, P, 1, c, true);
    ik_keys_nkro_report(&k, r);
    int n = 0;
    for (unsigned u = 0; u <= KB_USAGE_MAX; u++)
        n += bit(r, u);
    CHECK_EQ_U(n, held);
    boot_of(&k, b);
    const uint8_t phantom[8] = {0, 0, 1, 1, 1, 1, 1, 1};
    CHECK_MEM(b, phantom, 8);
    for (unsigned c = 1; c <= 10; c++)
        ik_keys_event(&k, P, 1, c, false);

    /* release follows the layer of the press: Fn down, 1 (F1) down, Fn up, 1 up -> F1 released */
    ik_keys_event(&k, P, 4, 0, true);
    ik_keys_event(&k, P, 0, 1, true);
    ik_keys_nkro_report(&k, r);
    CHECK(bit(r, 0x3A) && !bit(r, 0x1E));
    ik_keys_event(&k, P, 4, 0, false);
    ik_keys_nkro_report(&k, r);
    CHECK(bit(r, 0x3A));
    ik_keys_event(&k, P, 0, 1, false);
    ik_keys_nkro_report(&k, r);
    CHECK_MEM(r, zero, sizeof zero);

    /* both Fn keys: right Fn first, then left Fn (layer 1's (4,0) is transparent -> MO(1)); the layer stays until
     * both are up. (Layer 1's (4,10) is 0000 in keymap.md, so right Fn pressed under left Fn does nothing.) */
    ik_keys_event(&k, P, 4, 10, true);
    ik_keys_event(&k, P, 4, 0, true);
    ik_keys_event(&k, P, 4, 10, false);
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 0, 1), 0x003A);
    ik_keys_event(&k, P, 4, 0, false);
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 0, 1), 0x001E);
    ik_keys_event(&k, P, 4, 0, true);
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 4, 10), 0x0000);
    ik_keys_event(&k, P, 4, 0, false);

    /* Fn+S volume up, Fn+A volume down, Fn+D mute, Fn+F eject (consumer); Fn+Esc system power */
    ik_keys_event(&k, P, 4, 0, true);
    ik_keys_event(&k, P, 2, 2, true);
    CHECK_EQ_U(k.consumer, 0x00E9);
    ik_keys_event(&k, P, 2, 2, false);
    CHECK_EQ_U(k.consumer, 0);
    ik_keys_event(&k, P, 2, 1, true);
    CHECK_EQ_U(k.consumer, 0x00EA);
    ik_keys_event(&k, P, 2, 3, true);
    CHECK_EQ_U(k.consumer, 0x00E2);
    ik_keys_event(&k, P, 2, 1, false); /* releasing the older key keeps the newer one */
    CHECK_EQ_U(k.consumer, 0x00E2);
    ik_keys_event(&k, P, 2, 3, false);
    ik_keys_event(&k, P, 2, 4, true);
    CHECK_EQ_U(k.consumer, 0x00B8);
    ik_keys_event(&k, P, 2, 4, false);
    /* Fn+Esc: keyboard Power (usage 0x66), as ikarosu; Fn+P: consumer Play/Pause (0xCD) */
    ik_keys_event(&k, P, 0, 0, true);
    ik_keys_nkro_report(&k, r);
    CHECK(bit(r, 0x66) && k.system == 0);
    ik_keys_event(&k, P, 0, 0, false);
    ik_keys_nkro_report(&k, r);
    CHECK(!bit(r, 0x66));
    ik_keys_event(&k, P, 1, 10, true);
    CHECK_EQ_U(k.consumer, 0x00CD);
    ik_keys_event(&k, P, 1, 10, false);
    CHECK_EQ_U(k.consumer, 0);
    /* Fn+Tab Caps Lock, Fn+Ctrl does not type Ctrl (it is MO(3)) */
    ik_keys_event(&k, P, 1, 0, true);
    ik_keys_event(&k, P, 2, 0, true);
    ik_keys_nkro_report(&k, r);
    CHECK(bit(r, 0x39) && r[0] == 0);
    ik_keys_event(&k, P, 2, 0, false);
    ik_keys_event(&k, P, 1, 0, false);
    ik_keys_event(&k, P, 4, 0, false);

    /* thumbs: left/right buttons on every layer, middle = layer 2 */
    ik_keys_event(&k, P, 5, 4, true);
    ik_keys_event(&k, P, 5, 6, true);
    CHECK_EQ_U(ik_keys_buttons(&k), 0x03);
    ik_keys_event(&k, P, 5, 4, false);
    ik_keys_event(&k, P, 5, 6, false);
    CHECK_EQ_U(ik_keys_buttons(&k), 0);

    /* custom codes do nothing; layer 3's 0 = 0x7E00 */
    ik_keys_event(&k, P, 4, 0, true);
    ik_keys_event(&k, P, 2, 0, true);
    ik_keys_event(&k, P, 0, 10, true);
    ik_keys_nkro_report(&k, r);
    CHECK_MEM(r, zero, sizeof zero);
    ik_keys_event(&k, P, 0, 10, false);
    ik_keys_event(&k, P, 2, 0, false);
    ik_keys_event(&k, P, 4, 0, false);

    /* QK_MODS: 0x0329 = Ctrl+Shift+Esc, 0x1229 = RShift+Esc */
    static ik_keymap custom[KB_PROFILES];
    ik_profiles_default(custom);
    custom[0][0][0][0] = 0x0329;
    custom[0][0][0][1] = 0x1229;
    ik_keys_event(&k, custom, 0, 0, true);
    ik_keys_nkro_report(&k, r);
    CHECK(r[0] == 0x03 && bit(r, 0x29));
    ik_keys_event(&k, custom, 0, 1, true);
    ik_keys_nkro_report(&k, r);
    CHECK(r[0] == (0x03 | 0x20));
    ik_keys_event(&k, custom, 0, 0, false);
    ik_keys_nkro_report(&k, r);
    CHECK(r[0] == 0x20 && bit(r, 0x29)); /* Esc still held by the other key */
    ik_keys_event(&k, custom, 0, 1, false);
    ik_keys_nkro_report(&k, r);
    CHECK_MEM(r, zero, sizeof zero);

    /* duplicate press/release events are ignored */
    ik_keys_event(&k, P, 2, 1, true);
    ik_keys_event(&k, P, 2, 1, true);
    ik_keys_event(&k, P, 2, 1, false);
    ik_keys_nkro_report(&k, r);
    CHECK_MEM(r, zero, sizeof zero);
}

static int pop_all(ik_keys *k, uint8_t out[][KB_NKRO_REPORT_LEN], int max)
{
    int n = 0;
    while (n < max && ik_keys_pop_report(k, out[n]))
        n++;
    return n;
}

static void ordering(void)
{
    /* modifier first: a QK_MODS key arrives as [mods] then [mods + key]; release: [mods] then [] */
    static ik_keymap c[KB_PROFILES];
    ik_profiles_default(c);
    c[0][0][0][0] = 0x0329; /* Ctrl+Shift+Esc */
    ik_keys k;
    ik_keys_init(&k);
    uint8_t q[8][KB_NKRO_REPORT_LEN];
    ik_keys_event(&k, c, 0, 0, true);
    int n = pop_all(&k, q, 8);
    CHECK_EQ_U(n, 2);
    CHECK(q[0][0] == 0x03 && !bit(q[0], 0x29));
    CHECK(q[1][0] == 0x03 && bit(q[1], 0x29));
    ik_keys_event(&k, c, 0, 0, false);
    n = pop_all(&k, q, 8);
    CHECK_EQ_U(n, 2);
    CHECK(q[0][0] == 0x03 && !bit(q[0], 0x29));
    CHECK(q[1][0] == 0 && !bit(q[1], 0x29));
    /* a plain key: one report each way */
    ik_keys_event(&k, P, 2, 1, true);
    CHECK_EQ_U(pop_all(&k, q, 8), 1);
    ik_keys_event(&k, P, 2, 1, false);
    CHECK_EQ_U(pop_all(&k, q, 8), 1);
}

static void profiles(void)
{
    ik_keys k;
    ik_keys_init(&k);
    uint8_t r[KB_NKRO_REPORT_LEN];
    /* profile 1 bottom row: ◇ = Option (E2), Alt = Command (E3), 英数 91, かな 90 */
    CHECK_EQ_U(P[0][0][4][2], 0x00E2);
    CHECK_EQ_U(P[0][0][4][3], 0x00E3);
    /* profile 2: ◇ = Win, Alt = Alt, 無変換, 変換, カタカナ kept, layer 1 too */
    CHECK_EQ_U(P[1][0][4][2], 0x00E3);
    CHECK_EQ_U(P[1][0][4][3], 0x00E2);
    CHECK_EQ_U(P[1][0][4][4], 0x008B);
    CHECK_EQ_U(P[1][0][4][6], 0x008A);
    CHECK_EQ_U(P[1][0][4][7], 0x0088);
    CHECK_EQ_U(P[1][0][4][9], 0x00E6);
    CHECK_EQ_U(P[1][1][4][2], 0x00E3);
    CHECK_EQ_U(P[1][1][4][4], 0x008B);
    CHECK(memcmp(P[2], P[0], sizeof(ik_keymap)) == 0 && memcmp(P[3], P[0], sizeof(ik_keymap)) == 0);
    /* Fn2 + 2 selects profile 2: 英数 key now sends 無変換 */
    ik_keys_event(&k, P, 5, 5, true);
    ik_keys_event(&k, P, 0, 2, true);
    ik_keys_event(&k, P, 0, 2, false);
    ik_keys_event(&k, P, 5, 5, false);
    CHECK_EQ_U(k.profile, 1);
    ik_keys_event(&k, P, 4, 4, true);
    ik_keys_nkro_report(&k, r);
    CHECK(bit(r, 0x8B) && !bit(r, 0x91));
    ik_keys_event(&k, P, 4, 4, false);
    /* Fn2 + 英数 / かな: Cmd+[ / Cmd+] in profiles 1, 3, 4; mouse buttons 4 / 5 in profile 2 */
    CHECK_EQ_U(P[0][2][4][4], 0x0830);
    CHECK_EQ_U(P[0][2][4][6], 0x0832);
    CHECK_EQ_U(P[2][2][4][4], 0x0830);
    CHECK_EQ_U(P[1][2][4][4], 0x00D4);
    CHECK_EQ_U(P[1][2][4][6], 0x00D5);
    ik_keys_event(&k, P, 5, 5, true);
    ik_keys_event(&k, P, 4, 4, true);
    CHECK_EQ_U(ik_keys_buttons(&k), 0x08);
    ik_keys_event(&k, P, 4, 4, false);
    ik_keys_event(&k, P, 4, 6, true);
    CHECK_EQ_U(ik_keys_buttons(&k), 0x10);
    ik_keys_event(&k, P, 4, 6, false);
    ik_keys_event(&k, P, 5, 5, false);
    CHECK_EQ_U(ik_keys_buttons(&k), 0);
    {
        ik_keys m;
        ik_keys_init(&m);
        ik_keys_event(&m, P, 5, 5, true); /* profile 1 */
        ik_keys_event(&m, P, 4, 4, true);
        ik_keys_nkro_report(&m, r);
        CHECK(r[0] == 0x08 && bit(r, 0x30) && !bit(r, 0x91));
        ik_keys_event(&m, P, 4, 4, false);
        ik_keys_event(&m, P, 4, 6, true);
        ik_keys_nkro_report(&m, r);
        CHECK(r[0] == 0x08 && bit(r, 0x32) && !bit(r, 0x30));
        ik_keys_event(&m, P, 4, 6, false);
        ik_keys_event(&m, P, 5, 5, false);
        ik_keys_nkro_report(&m, r);
        CHECK(r[0] == 0 && !bit(r, 0x32));
    }
    /* natural flags: profile 2 on, keys act on the current profile */
    CHECK(k.natural_scroll == 0x02 && k.natural_point == 0x02);
    static ik_keymap c[KB_PROFILES];
    ik_profiles_default(c);
    c[1][0][0][5] = 0x7E30; /* natural scroll toggle on 5 */
    c[0][0][0][5] = 0x7E31; /* natural pointing on, profile 1 */
    ik_keys_event(&k, c, 0, 5, true);
    ik_keys_event(&k, c, 0, 5, false);
    CHECK_EQ_U(k.natural_scroll, 0x00);
    k.profile = 0;
    ik_keys_event(&k, c, 0, 5, true);
    ik_keys_event(&k, c, 0, 5, false);
    CHECK_EQ_U(k.natural_point, 0x03);
    /* a key held across a profile switch releases what it pressed */
    k.profile = 1;
    ik_keys_event(&k, P, 4, 4, true);     /* 無変換 */
    k.profile = 0;
    ik_keys_event(&k, P, 4, 4, false);
    ik_keys_nkro_report(&k, r);
    CHECK(!bit(r, 0x8B) && !bit(r, 0x91));
}

static void controls(void)
{
    /* controls.md vectors 1-3 */
    ik_keys k;
    ik_keys_init(&k);
    CHECK(k.pads == 0x0F && k.stick == 5 && k.accel && k.profile == 0 && !k.ansi);
    static ik_keymap c[KB_PROFILES];
    ik_profiles_default(c);
    c[0][0][0][1] = 0x7E1A; /* slower */
    c[0][0][0][2] = 0x7E19; /* faster */
    c[0][0][0][3] = 0x7E11; /* FL toggle */
    c[0][0][0][4] = 0x7E0C; /* pads toggle */
    c[0][0][0][5] = 0x7E0A; /* pads on */
    c[0][0][0][6] = 0x7E27; /* accel toggle */
    c[0][0][0][7] = 0x7E1B + 6; /* stick 7 */
#define TAP(col) (ik_keys_event(&k, c, 0, col, true), ik_keys_event(&k, c, 0, col, false))
    for (int i = 0; i < 6; i++)
        TAP(1);
    CHECK_EQ_U(k.stick, 1);
    for (int i = 0; i < 12; i++)
        TAP(2);
    CHECK_EQ_U(k.stick, 10);
    TAP(3);
    CHECK_EQ_U(k.pads, 0x0D); /* SL FL FR SR = 1 0 1 1 */
    TAP(4);
    CHECK_EQ_U(k.pads, 0x02); /* 0 1 0 0 */
    TAP(5);
    CHECK_EQ_U(k.pads, 0x0F);
    TAP(6);
    CHECK(!k.accel);
    TAP(7);
    CHECK_EQ_U(k.stick, 7);
#undef TAP
}

static void ansi(void)
{
    ik_keys k;
    ik_keys_init(&k);
    uint8_t q[8][KB_NKRO_REPORT_LEN], r[KB_NKRO_REPORT_LEN];
    /* Fn2 + right Shift turns it on */
    ik_keys_event(&k, P, 5, 5, true);
    ik_keys_event(&k, P, 3, 13, true);
    ik_keys_event(&k, P, 3, 13, false);
    ik_keys_event(&k, P, 5, 5, false);
    CHECK(k.ansi);
    pop_all(&k, q, 8);
    /* ^ alone -> Shift+6, in two reports */
    ik_keys_event(&k, P, 0, 12, true);
    int n = pop_all(&k, q, 8);
    CHECK_EQ_U(n, 2);
    CHECK(q[0][0] == 0x02 && !bit(q[0], 0x23));
    CHECK(q[1][0] == 0x02 && bit(q[1], 0x23));
    ik_keys_event(&k, P, 0, 12, false);
    n = pop_all(&k, q, 8);
    CHECK(n == 2 && q[0][0] == 0x02 && !bit(q[0], 0x23) && q[1][0] == 0);
    /* ¥ alone -> 0x31 */
    ik_keys_event(&k, P, 1, 14, true);
    ik_keys_nkro_report(&k, r);
    CHECK(bit(r, 0x31) && !bit(r, 0x89) && r[0] == 0);
    ik_keys_event(&k, P, 1, 14, false);
    /* with Shift: 2 -> Shift+', 7 -> ' with Shift lifted, 0 -> nothing */
    ik_keys_event(&k, P, 3, 0, true);
    ik_keys_event(&k, P, 0, 2, true);
    ik_keys_nkro_report(&k, r);
    CHECK(r[0] == 0x02 && bit(r, 0x34) && !bit(r, 0x1F));
    ik_keys_event(&k, P, 0, 2, false);
    pop_all(&k, q, 8);
    ik_keys_event(&k, P, 0, 7, true);
    n = pop_all(&k, q, 8);
    CHECK(n == 2 && q[0][0] == 0 && !bit(q[0], 0x34) && q[1][0] == 0 && bit(q[1], 0x34));
    ik_keys_event(&k, P, 0, 7, false);
    n = pop_all(&k, q, 8);
    CHECK(n == 2 && q[0][0] == 0 && !bit(q[0], 0x34) && q[1][0] == 0x02); /* Shift back after the key */
    ik_keys_event(&k, P, 0, 10, true);
    ik_keys_nkro_report(&k, r);
    CHECK(r[0] == 0x02 && !bit(r, 0x27));
    ik_keys_event(&k, P, 0, 10, false);
    /* ろ with Shift -> Shift+- ; ろ alone -> \ */
    ik_keys_event(&k, P, 3, 11, true);
    ik_keys_nkro_report(&k, r);
    CHECK(r[0] == 0x02 && bit(r, 0x2D));
    ik_keys_event(&k, P, 3, 11, false);
    ik_keys_event(&k, P, 3, 0, false);
    ik_keys_event(&k, P, 3, 11, true);
    ik_keys_nkro_report(&k, r);
    CHECK(r[0] == 0 && bit(r, 0x31));
    ik_keys_event(&k, P, 3, 11, false);
    /* letters pass through; Fn2 + right Shift again turns it off */
    ik_keys_event(&k, P, 2, 1, true);
    ik_keys_nkro_report(&k, r);
    CHECK(bit(r, 0x04));
    ik_keys_event(&k, P, 2, 1, false);
    ik_keys_event(&k, P, 5, 5, true);
    ik_keys_event(&k, P, 3, 13, true);
    ik_keys_event(&k, P, 3, 13, false);
    ik_keys_event(&k, P, 5, 5, false);
    CHECK(!k.ansi);
    ik_keys_event(&k, P, 0, 12, true);
    ik_keys_nkro_report(&k, r);
    CHECK(r[0] == 0 && bit(r, 0x2E));
    ik_keys_event(&k, P, 0, 12, false);
    /* on again, then Fn2 + 3 leaves it and selects profile 3 */
    k.ansi = true;
    ik_keys_event(&k, P, 5, 5, true);
    ik_keys_event(&k, P, 0, 3, true);
    ik_keys_event(&k, P, 0, 3, false);
    ik_keys_event(&k, P, 5, 5, false);
    CHECK(!k.ansi && k.profile == 2);
    /* plain right Shift and the language keys leave the mode and act normally; left Shift and Esc do not */
    k.ansi = true;
    ik_keys_event(&k, P, 3, 0, true);
    ik_keys_event(&k, P, 3, 0, false);
    ik_keys_event(&k, P, 0, 0, true);
    ik_keys_event(&k, P, 0, 0, false);
    CHECK(k.ansi);
    ik_keys_event(&k, P, 3, 13, true);
    ik_keys_nkro_report(&k, r);
    CHECK(!k.ansi && r[0] == 0x20);
    ik_keys_event(&k, P, 3, 13, false);
    k.ansi = true;
    ik_keys_event(&k, P, 4, 4, true); /* 英数 */
    ik_keys_nkro_report(&k, r);
    CHECK(!k.ansi && bit(r, 0x91));
    ik_keys_event(&k, P, 4, 4, false);
    k.ansi = true;
    ik_keys_event(&k, P, 4, 7, true); /* カタカナ */
    CHECK(!k.ansi);
    ik_keys_event(&k, P, 4, 7, false);
    k.ansi = true;
    k.profile = 1;
    ik_keys_event(&k, P, 4, 6, true); /* 変換 in profile 2 */
    CHECK(!k.ansi);
    ik_keys_event(&k, P, 4, 6, false);
    k.profile = 0;
    /* a key held when the mode ends releases its translation */
    k.ansi = true;
    ik_keys_event(&k, P, 1, 14, true); /* ¥ -> 0x31 */
    k.ansi = false;
    ik_keys_event(&k, P, 1, 14, false);
    ik_keys_nkro_report(&k, r);
    CHECK(!bit(r, 0x31) && !bit(r, 0x89));
}

static void presence_leds(void)
{
    /* vial.md "Presence chord" LED patterns and priorities */
    CHECK_EQ_U(ik_led_mode_pick(0, 0, 0, 0, 0), LED_OFF);
    CHECK_EQ_U(ik_led_mode_pick(0, 0, 0, 0, 1), LED_ANSI);
    CHECK_EQ_U(ik_led_mode_pick(0, 0, 0, 1, 1), LED_PENDING);
    CHECK_EQ_U(ik_led_mode_pick(0, 0, 1, 1, 0), LED_CHORD);
    CHECK_EQ_U(ik_led_mode_pick(0, 0, 1, 0, 0), LED_OFF); /* "asdf" typed with nothing pending: dark */
    CHECK_EQ_U(ik_led_mode_pick(0, 1, 1, 0, 1), LED_GRANTED);
    CHECK_EQ_U(ik_led_mode_pick(1, 1, 1, 1, 1), LED_CONFLICT);
    ik_led_frame f = ik_led_frame_at(LED_PENDING, 100);
    CHECK(f.leds == 0x0F && f.rgb == LED_B);
    f = ik_led_frame_at(LED_PENDING, 600);
    CHECK(f.leds == 0);
    f = ik_led_frame_at(LED_GRANTED, 260);
    CHECK(f.leds == 0);
    f = ik_led_frame_at(LED_GRANTED, 510);
    CHECK(f.leds == 0x0F && f.rgb == LED_B);
    f = ik_led_frame_at(LED_CONFLICT, 0);
    CHECK(f.leds == 0x0F && f.rgb == LED_R);
    f = ik_led_frame_at(LED_CHORD, 777);
    CHECK(f.leds == 0x0F && f.rgb == LED_B);
    f = ik_led_frame_at(LED_ANSI, 130);
    CHECK(f.leds == 0x04 && f.rgb == (LED_R | LED_G)); /* LED 3, yellow */
}

static void ansi_led(void)
{
    /* controls.md vector 10 */
    CHECK_EQ_U(ik_ansi_led_slot(0), 4);
    CHECK_EQ_U(ik_ansi_led_slot(124), 4);
    CHECK_EQ_U(ik_ansi_led_slot(125), 3);
    CHECK_EQ_U(ik_ansi_led_slot(250), 2);
    CHECK_EQ_U(ik_ansi_led_slot(375), 1);
    CHECK_EQ_U(ik_ansi_led_slot(499), 1);
    CHECK_EQ_U(ik_ansi_led_slot(500), 0);
    CHECK_EQ_U(ik_ansi_led_slot(999), 0);
    CHECK_EQ_U(ik_ansi_led_slot(1000), 4);
    CHECK_EQ_U(ik_ansi_led_slot(123456789ull * 1000u + 300u), 2);
}

static void bt_leds_and_controls(void)
{
    /* bluetooth.md "Status LEDs": pairing on slot 3 = LED 3 blue, 4 Hz; connected = steady */
    ik_led_frame f = ik_led_frame_arg(LED_BT_PAIRING, 3, 10);
    CHECK(f.leds == 0x04 && f.rgb == LED_B);
    f = ik_led_frame_arg(LED_BT_PAIRING, 3, 130);
    CHECK(f.leds == 0);
    f = ik_led_frame_arg(LED_BT_PAIRING, 3, 260);
    CHECK(f.leds == 0x04);
    f = ik_led_frame_arg(LED_BT_CONNECTED, 1, 999);
    CHECK(f.leds == 0x01 && f.rgb == LED_B);
    /* output switched: white; slot 2 blinks 3 times; USB runs 1-2-3-4 */
    const uint8_t white = LED_R | LED_G | LED_B;
    f = ik_led_frame_arg(LED_OUT_BT, 2, 0);
    CHECK(f.leds == 0x02 && f.rgb == white);
    f = ik_led_frame_arg(LED_OUT_BT, 2, 300);
    CHECK(f.leds == 0);
    f = ik_led_frame_arg(LED_OUT_BT, 2, 1100);
    CHECK(f.leds == 0x02);
    f = ik_led_frame_arg(LED_OUT_BT, 2, 1500);
    CHECK(f.leds == 0);
    const uint8_t run[4] = {0x01, 0x02, 0x04, 0x08};
    for (unsigned i = 0; i < 4; i++) {
        f = ik_led_frame_arg(LED_OUT_USB, 0, i * 150u + 10u);
        CHECK(f.leds == run[i] && f.rgb == white);
    }
    f = ik_led_frame_arg(LED_OUT_USB, 0, 600);
    CHECK(f.leds == 0);
    /* power.md "Battery display" */
    f = ik_led_frame_arg(LED_BATTERY, 3, 0);
    CHECK(f.leds == 0x0F && f.rgb == LED_G);
    f = ik_led_frame_arg(LED_BATTERY, 2, 0);
    CHECK(f.leds == 0x07 && f.rgb == LED_G);
    f = ik_led_frame_arg(LED_BATTERY, 1, 0);
    CHECK(f.leds == 0x03 && f.rgb == LED_G);
    f = ik_led_frame_arg(LED_BATTERY, 0, 0);
    CHECK(f.leds == 0x01 && f.rgb == LED_R);
    f = ik_led_frame_arg(LED_BATTERY, 4, 0);
    CHECK(f.leds == 0x0F && f.rgb == LED_B);
    /* Fn+Ctrl+2 (layer 3) asks the keyboard task for BT 2; Fn+Ctrl+0 for USB; Fn+Ctrl+Q for Pair (current) */
    ik_keys k;
    ik_keys_init(&k);
    const struct { unsigned col; uint8_t want; } v[] = {{2, CK_BT_2 + 1}, {10, CK_USB + 1}};
    for (unsigned i = 0; i < 2; i++) {
        k.control_req = 0;
        ik_keys_event(&k, P, 4, 0, true); /* Fn */
        ik_keys_event(&k, P, 2, 0, true); /* Ctrl -> layer 3 */
        ik_keys_event(&k, P, 0, v[i].col, true);
        ik_keys_event(&k, P, 0, v[i].col, false);
        ik_keys_event(&k, P, 2, 0, false);
        ik_keys_event(&k, P, 4, 0, false);
        CHECK_EQ_U(k.control_req, v[i].want);
    }
    k.control_req = 0;
    ik_keys_event(&k, P, 4, 0, true);
    ik_keys_event(&k, P, 2, 0, true);
    ik_keys_event(&k, P, 1, 1, true);
    ik_keys_event(&k, P, 1, 1, false);
    ik_keys_event(&k, P, 2, 0, false);
    ik_keys_event(&k, P, 4, 0, false);
    CHECK_EQ_U(k.control_req, CK_PAIR + 1);
    /* Fn+Q pairs (ikarosu's key) */
    k.control_req = 0;
    ik_keys_event(&k, P, 4, 0, true);
    ik_keys_event(&k, P, 1, 1, true);
    ik_keys_event(&k, P, 1, 1, false);
    ik_keys_event(&k, P, 4, 0, false);
    CHECK_EQ_U(k.control_req, CK_PAIR + 1);
}

int main(void)
{
    ik_profiles_default(P);
    bt_leds_and_controls();
    ansi_led();
    presence_leds();
    debounce_vectors();
    virtual_positions();
    keymap_matches_spec();
    keymap_vectors();
    reports();
    ordering();
    profiles();
    controls();
    ansi();
    TEST_DONE("test_keyboard");
}

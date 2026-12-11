/* Test vectors of docs/spec/matrix.md and keymap.md, and the key-processing behaviour recorded in DECISIONS.md. */
#include "../firmware/keyboard/debounce.h"
#include "../firmware/keyboard/keymap.h"
#include "../firmware/keyboard/keys.h"
#include "check.h"

#include <stdlib.h>

static const ik_keymap *KM = &ik_default_keymap;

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
    ik_keys_event(&k, KM, 5, 5, true);
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 2, 1), 0x0004);
    ik_keys_event(&k, KM, 5, 5, false);
    /* vector 4: (5,6) on every layer -> right button */
    for (int l = 0; l < 4; l++) {
        uint16_t kc = (*KM)[l][5][6];
        CHECK(kc == 0x00D2 || (kc == 0x0001 && (*KM)[0][5][6] == 0x00D2));
    }
    /* vector 5: Fn+Ctrl+2 */
    ik_keys_event(&k, KM, 4, 0, true); /* Fn */
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 2, 0), 0x5223);
    ik_keys_event(&k, KM, 2, 0, true); /* Ctrl on layer 1 = MO(3) */
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 0, 2), 0x7E02);
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 1, 1), 0x7E28); /* Fn+Ctrl+Q */
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 1, 2), 0x001A); /* Fn+Ctrl+W -> W */
    ik_keys_event(&k, KM, 2, 0, false);
    ik_keys_event(&k, KM, 4, 0, false);
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 0, 2), 0x001F);
}

static int bit(const uint8_t *rep, unsigned usage) { return (rep[1 + usage / 8] >> (usage % 8)) & 1; }

static void reports(void)
{
    ik_keys k;
    uint8_t r[KB_NKRO_REPORT_LEN], b[KB_BOOT_REPORT_LEN];
    ik_keys_init(&k);

    /* A, then Shift+A */
    ik_keys_event(&k, KM, 2, 1, true);
    ik_keys_nkro_report(&k, r);
    CHECK(bit(r, 0x04) && r[0] == 0);
    ik_keys_event(&k, KM, 3, 0, true);
    ik_keys_nkro_report(&k, r);
    CHECK(r[0] == 0x02 && bit(r, 0x04));
    ik_keys_boot_report(&k, b);
    const uint8_t want_b[8] = {0x02, 0, 0x04, 0, 0, 0, 0, 0};
    CHECK_MEM(b, want_b, 8);
    ik_keys_event(&k, KM, 3, 0, false);
    ik_keys_event(&k, KM, 2, 1, false);
    ik_keys_nkro_report(&k, r);
    const uint8_t zero[KB_NKRO_REPORT_LEN] = {0};
    CHECK_MEM(r, zero, sizeof zero);

    /* JIS keys: International1-3 and LANG1/2 fit the bitmap */
    ik_keys_event(&k, KM, 3, 11, true); /* ろ 0x87 */
    ik_keys_event(&k, KM, 1, 14, true); /* ¥ 0x89 */
    ik_keys_event(&k, KM, 4, 4, true);  /* 英数 0x91 */
    ik_keys_event(&k, KM, 4, 6, true);  /* かな 0x90 */
    ik_keys_nkro_report(&k, r);
    CHECK(bit(r, 0x87) && bit(r, 0x89) && bit(r, 0x91) && bit(r, 0x90));
    ik_keys_event(&k, KM, 3, 11, false);
    ik_keys_event(&k, KM, 1, 14, false);
    ik_keys_event(&k, KM, 4, 4, false);
    ik_keys_event(&k, KM, 4, 6, false);

    /* NKRO: every letter row held, boot report shows rollover */
    int held = 0;
    for (unsigned c = 1; c <= 10; c++, held++)
        ik_keys_event(&k, KM, 1, c, true);
    ik_keys_nkro_report(&k, r);
    int n = 0;
    for (unsigned u = 0; u <= KB_USAGE_MAX; u++)
        n += bit(r, u);
    CHECK_EQ_U(n, held);
    ik_keys_boot_report(&k, b);
    const uint8_t phantom[8] = {0, 0, 1, 1, 1, 1, 1, 1};
    CHECK_MEM(b, phantom, 8);
    for (unsigned c = 1; c <= 10; c++)
        ik_keys_event(&k, KM, 1, c, false);

    /* release follows the layer of the press: Fn down, 1 (F1) down, Fn up, 1 up -> F1 released */
    ik_keys_event(&k, KM, 4, 0, true);
    ik_keys_event(&k, KM, 0, 1, true);
    ik_keys_nkro_report(&k, r);
    CHECK(bit(r, 0x3A) && !bit(r, 0x1E));
    ik_keys_event(&k, KM, 4, 0, false);
    ik_keys_nkro_report(&k, r);
    CHECK(bit(r, 0x3A));
    ik_keys_event(&k, KM, 0, 1, false);
    ik_keys_nkro_report(&k, r);
    CHECK_MEM(r, zero, sizeof zero);

    /* both Fn keys: right Fn first, then left Fn (layer 1's (4,0) is transparent -> MO(1)); the layer stays until
     * both are up. (Layer 1's (4,10) is 0000 in keymap.md, so right Fn pressed under left Fn does nothing.) */
    ik_keys_event(&k, KM, 4, 10, true);
    ik_keys_event(&k, KM, 4, 0, true);
    ik_keys_event(&k, KM, 4, 10, false);
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 0, 1), 0x003A);
    ik_keys_event(&k, KM, 4, 0, false);
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 0, 1), 0x001E);
    ik_keys_event(&k, KM, 4, 0, true);
    CHECK_EQ_U(ik_keys_resolve(&k, KM, 4, 10), 0x0000);
    ik_keys_event(&k, KM, 4, 0, false);

    /* Fn+S volume up, Fn+A volume down, Fn+D mute, Fn+F eject (consumer); Fn+Esc system power */
    ik_keys_event(&k, KM, 4, 0, true);
    ik_keys_event(&k, KM, 2, 2, true);
    CHECK_EQ_U(k.consumer, 0x00E9);
    ik_keys_event(&k, KM, 2, 2, false);
    CHECK_EQ_U(k.consumer, 0);
    ik_keys_event(&k, KM, 2, 1, true);
    CHECK_EQ_U(k.consumer, 0x00EA);
    ik_keys_event(&k, KM, 2, 3, true);
    CHECK_EQ_U(k.consumer, 0x00E2);
    ik_keys_event(&k, KM, 2, 1, false); /* releasing the older key keeps the newer one */
    CHECK_EQ_U(k.consumer, 0x00E2);
    ik_keys_event(&k, KM, 2, 3, false);
    ik_keys_event(&k, KM, 2, 4, true);
    CHECK_EQ_U(k.consumer, 0x00B8);
    ik_keys_event(&k, KM, 2, 4, false);
    ik_keys_event(&k, KM, 0, 0, true);
    CHECK_EQ_U(k.system, 1);
    ik_keys_event(&k, KM, 0, 0, false);
    CHECK_EQ_U(k.system, 0);
    /* Fn+Tab Caps Lock, Fn+Ctrl does not type Ctrl (it is MO(3)) */
    ik_keys_event(&k, KM, 1, 0, true);
    ik_keys_event(&k, KM, 2, 0, true);
    ik_keys_nkro_report(&k, r);
    CHECK(bit(r, 0x39) && r[0] == 0);
    ik_keys_event(&k, KM, 2, 0, false);
    ik_keys_event(&k, KM, 1, 0, false);
    ik_keys_event(&k, KM, 4, 0, false);

    /* thumbs: left/right buttons on every layer, middle = layer 2 */
    ik_keys_event(&k, KM, 5, 4, true);
    ik_keys_event(&k, KM, 5, 6, true);
    CHECK_EQ_U(ik_keys_buttons(&k), 0x03);
    ik_keys_event(&k, KM, 5, 4, false);
    ik_keys_event(&k, KM, 5, 6, false);
    CHECK_EQ_U(ik_keys_buttons(&k), 0);

    /* custom codes do nothing; layer 3's 0 = 0x7E00 */
    ik_keys_event(&k, KM, 4, 0, true);
    ik_keys_event(&k, KM, 2, 0, true);
    ik_keys_event(&k, KM, 0, 10, true);
    ik_keys_nkro_report(&k, r);
    CHECK_MEM(r, zero, sizeof zero);
    ik_keys_event(&k, KM, 0, 10, false);
    ik_keys_event(&k, KM, 2, 0, false);
    ik_keys_event(&k, KM, 4, 0, false);

    /* QK_MODS: 0x0329 = Ctrl+Shift+Esc, 0x1229 = RShift+Esc */
    static ik_keymap custom;
    memcpy(custom, ik_default_keymap, sizeof custom);
    custom[0][0][0] = 0x0329;
    custom[0][0][1] = 0x1229;
    ik_keys_event(&k, (const ik_keymap *)&custom, 0, 0, true);
    ik_keys_nkro_report(&k, r);
    CHECK(r[0] == 0x03 && bit(r, 0x29));
    ik_keys_event(&k, (const ik_keymap *)&custom, 0, 1, true);
    ik_keys_nkro_report(&k, r);
    CHECK(r[0] == (0x03 | 0x20));
    ik_keys_event(&k, (const ik_keymap *)&custom, 0, 0, false);
    ik_keys_nkro_report(&k, r);
    CHECK(r[0] == 0x20 && bit(r, 0x29)); /* Esc still held by the other key */
    ik_keys_event(&k, (const ik_keymap *)&custom, 0, 1, false);
    ik_keys_nkro_report(&k, r);
    CHECK_MEM(r, zero, sizeof zero);

    /* duplicate press/release events are ignored */
    ik_keys_event(&k, KM, 2, 1, true);
    ik_keys_event(&k, KM, 2, 1, true);
    ik_keys_event(&k, KM, 2, 1, false);
    ik_keys_nkro_report(&k, r);
    CHECK_MEM(r, zero, sizeof zero);
}

int main(void)
{
    debounce_vectors();
    virtual_positions();
    keymap_matches_spec();
    keymap_vectors();
    reports();
    TEST_DONE("test_keyboard");
}

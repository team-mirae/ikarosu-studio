/*
 * Keyboard firmware USB function (1209:494C) and the glue from matrix to HID reports and bada-tide.
 *
 * Interfaces (DECISIONS.md, D-HID):
 *   0    HID keyboard, boot subclass: NKRO bitmap in report protocol, the 8-byte boot report in boot protocol
 *   1    HID with report IDs: 1 mouse (thumb buttons, pointing stick), 2 consumer control, 3 system control
 *   2    HID vendor (usage page 0xFF00, 64-byte in/out): bada-tide v2.1 (docs/spec/tide.md)
 *   3,4  CDC-ACM diagnostic console, only when DIP SW2 was ON at start-up
 * Vial's raw HID interface (vial.md) comes with the Vial flash.
 */
#include <string.h>

#include "../console/port.h"
#include "../platform/platform.h"
#include "../platform/regs.h"
#include "../tide/tide.h"
#include "debounce.h"
#include "keyboard.h"
#include "keymap.h"
#include "keys.h"
#include "leds.h"
#include "pointer.h"
#include "presence.h"
#include "stick.h"
#include "storage.h"
#include "../vial/vial.h"
#include "../console/console.h"
#include "../i2c/eeprom.h"
#include "../i2c/i2c.h"
#include "../bt/bt.h"
#include "../bt/bt_hw.h"
#include "tusb.h"

void matrix_init(void);

#define IK_USB_VID 0x1209
#define IK_USB_PID 0x494C

enum { ITF_KBD, ITF_EXTRA, ITF_TIDE, ITF_VIAL, ITF_CDC_COMM, ITF_CDC_DATA };
enum { HID_KBD, HID_EXTRA, HID_TIDE, HID_VIAL, HID_COUNT }; /* TinyUSB HID instances, in interface order */
/* Every HID interface in the configuration needs a TinyUSB HID instance, or SET_CONFIGURATION is stalled (seen on
 * hardware 2026-12-11: the image then fell back to PFU's updater after the 20 s deadline). */
_Static_assert(CFG_TUD_HID == HID_COUNT, "CFG_TUD_HID must equal the number of HID interfaces");
enum { RID_MOUSE = 1, RID_CONSUMER = 2, RID_SYSTEM = 3 };

#define EP_KBD 0x81
#define EP_EXTRA 0x82
#define EP_TIDE_OUT 0x03
#define EP_TIDE_IN 0x83
#define EP_VIAL_OUT 0x04
#define EP_VIAL_IN 0x84
#define EP_CDC_NOTIFY 0x85
#define EP_CDC_OUT 0x06
#define EP_CDC_IN 0x86

/* ------------------------------------------------------------------------------------------- descriptors */

/* Report protocol: modifiers byte, then one bit per keyboard usage 0x00-0xA7 (21 bytes); LED output report. */
static const uint8_t desc_kbd[] = {
    0x05, 0x01,         /* Usage Page (Generic Desktop) */
    0x09, 0x06,         /* Usage (Keyboard) */
    0xA1, 0x01,         /* Collection (Application) */
    0x05, 0x07,         /*   Usage Page (Keyboard/Keypad) */
    0x19, 0xE0,         /*   Usage Minimum (Left Control) */
    0x29, 0xE7,         /*   Usage Maximum (Right GUI) */
    0x15, 0x00,         /*   Logical Minimum (0) */
    0x25, 0x01,         /*   Logical Maximum (1) */
    0x75, 0x01,         /*   Report Size (1) */
    0x95, 0x08,         /*   Report Count (8) */
    0x81, 0x02,         /*   Input (Data, Variable, Absolute): modifiers */
    0x19, 0x00,         /*   Usage Minimum (0) */
    0x29, KB_USAGE_MAX, /*   Usage Maximum (0xA7) */
    0x95, (KB_USAGE_MAX + 1), /* Report Count (168) */
    0x81, 0x02,         /*   Input (Data, Variable, Absolute): key bitmap */
    0x05, 0x08,         /*   Usage Page (LEDs) */
    0x19, 0x01,         /*   Usage Minimum (Num Lock) */
    0x29, 0x05,         /*   Usage Maximum (Kana) */
    0x95, 0x05,         /*   Report Count (5) */
    0x91, 0x02,         /*   Output (Data, Variable, Absolute) */
    0x95, 0x01,         /*   Report Count (1) */
    0x75, 0x03,         /*   Report Size (3) */
    0x91, 0x01,         /*   Output (Constant): padding */
    0xC0,               /* End Collection */
};

static const uint8_t desc_extra[] = {
    TUD_HID_REPORT_DESC_MOUSE(HID_REPORT_ID(RID_MOUSE)),
    TUD_HID_REPORT_DESC_CONSUMER(HID_REPORT_ID(RID_CONSUMER)),
    TUD_HID_REPORT_DESC_SYSTEM_CONTROL(HID_REPORT_ID(RID_SYSTEM)),
};

/* Usage page 0xFF00, usage 1, 64-byte input and output reports, no report ID (tide.md). */
static const uint8_t desc_tide[] = {TUD_HID_REPORT_DESC_GENERIC_INOUT(TIDE_REPORT)};

/* Vial / VIA raw HID: usage page 0xFF60, usage 0x61, 32-byte input and output reports, no report ID (vial.md).
 * The endpoints are 64 bytes: TinyUSB arms HID OUT transfers for CFG_TUD_HID_EP_BUFSIZE (64), so with a 32-byte
 * endpoint a 32-byte request is a full packet and the transfer waits for the next request (seen on hardware
 * 2026-12-11: every reply one request late, every second one lost). With 64, a 32-byte request is a short packet. */
#define VIAL_EP_SIZE 64
static const uint8_t desc_vial[] = {
    0x06, 0x60, 0xFF, /* Usage Page (0xFF60) */
    0x09, 0x61,       /* Usage (0x61) */
    0xA1, 0x01,       /* Collection (Application) */
    0x09, 0x62, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x95, VIAL_REPORT, 0x75, 0x08, 0x81, 0x02, /* Input: 32 bytes */
    0x09, 0x63, 0x15, 0x00, 0x26, 0xFF, 0x00, 0x95, VIAL_REPORT, 0x75, 0x08, 0x91, 0x02, /* Output: 32 bytes */
    0xC0,
};

const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance)
{
    switch (instance) {
    case HID_KBD: return desc_kbd;
    case HID_EXTRA: return desc_extra;
    case HID_TIDE: return desc_tide;
    default: return desc_vial;
    }
}

enum { STR_LANG, STR_MANUFACTURER, STR_PRODUCT, STR_SERIAL };

static const tusb_desc_device_t device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    .bDeviceClass = TUSB_CLASS_MISC, /* interface association for the optional CDC function */
    .bDeviceSubClass = MISC_SUBCLASS_COMMON,
    .bDeviceProtocol = MISC_PROTOCOL_IAD,
    .bMaxPacketSize0 = CFG_TUD_ENDPOINT0_SIZE,
    .idVendor = IK_USB_VID,
    .idProduct = IK_USB_PID,
    .bcdDevice = 0x0001,
    .iManufacturer = STR_MANUFACTURER,
    .iProduct = STR_PRODUCT,
    .iSerialNumber = STR_SERIAL,
    .bNumConfigurations = 1,
};

const uint8_t *tud_descriptor_device_cb(void) { return (const uint8_t *)&device; }

#define HID_PART                                                                                                   \
    TUD_HID_DESCRIPTOR(ITF_KBD, 0, HID_ITF_PROTOCOL_KEYBOARD, sizeof(desc_kbd), EP_KBD, 32, 1),                    \
        TUD_HID_DESCRIPTOR(ITF_EXTRA, 0, HID_ITF_PROTOCOL_NONE, sizeof(desc_extra), EP_EXTRA, 16, 1),              \
        TUD_HID_INOUT_DESCRIPTOR(ITF_TIDE, 0, HID_ITF_PROTOCOL_NONE, sizeof(desc_tide), EP_TIDE_OUT, EP_TIDE_IN,   \
                                 TIDE_REPORT, 1),                                                                \
        TUD_HID_INOUT_DESCRIPTOR(ITF_VIAL, 0, HID_ITF_PROTOCOL_NONE, sizeof(desc_vial), EP_VIAL_OUT, EP_VIAL_IN,   \
                                 VIAL_EP_SIZE, 1)

#define LEN_HID_ONLY (TUD_CONFIG_DESC_LEN + 2 * TUD_HID_DESC_LEN + 2 * TUD_HID_INOUT_DESC_LEN)
#define LEN_WITH_CDC (LEN_HID_ONLY + TUD_CDC_DESC_LEN)

static const uint8_t config_hid_only[] = {
    TUD_CONFIG_DESCRIPTOR(1, 4, 0, LEN_HID_ONLY, 0x00, 100),
    HID_PART,
};

static const uint8_t config_with_cdc[] = {
    TUD_CONFIG_DESCRIPTOR(1, 6, 0, LEN_WITH_CDC, 0x00, 100),
    HID_PART,
    TUD_CDC_DESCRIPTOR(ITF_CDC_COMM, 0, EP_CDC_NOTIFY, 8, EP_CDC_OUT, EP_CDC_IN, 64),
};

const uint8_t *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    return g_boot.sw2 ? config_with_cdc : config_hid_only;
}

static uint16_t string_buf[1 + 32];

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    (void)langid;
    static const char *const fixed[] = {
        [STR_MANUFACTURER] = "ikarosu-studio",
        [STR_PRODUCT] = "HHKB Studio",
    };
    char serial[25];
    const char *s;
    unsigned n = 0;
    switch (index) {
    case STR_LANG:
        string_buf[1] = 0x0409;
        n = 1;
        break;
    case STR_MANUFACTURER:
    case STR_PRODUCT:
        s = fixed[index];
        while (s[n] && n < 32) {
            string_buf[1 + n] = (uint8_t)s[n];
            n++;
        }
        break;
    case STR_SERIAL: /* Vial finds keyboards by this magic serial (vial.md; as ikarosu) */
        s = "vial:f64c2b3c";
        while (s[n]) {
            string_buf[1 + n] = (uint8_t)s[n];
            n++;
        }
        (void)serial;
        break;
    default:
        return NULL;
    }
    string_buf[0] = (uint16_t)(TUSB_DESC_STRING << 8 | (2u * n + 2u));
    return string_buf;
}

/* ------------------------------------------------------------------------------------------------ state */

static ik_keymap profiles[KB_PROFILES]; /* RAM: Vial edits the active one */
static ik_bt bt;                        /* Bluetooth link (bluetooth.md); output USB at every start */
static bool bt_started;
static uint16_t passkey_swallowed[DB_ROWS]; /* keys pressed during passkey entry: their releases are swallowed too */
#define BATTERY_SHOW_MS 3000u
#define BT_CONNECTED_SHOW_MS 2000u
static uint64_t battery_show_until;
static uint64_t out_show_from; /* an output control was used: show where it went (bluetooth.md "Status LEDs") */
static uint8_t out_show;       /* 0 none, 1 USB, 2-5 slot 1-4 */
static ik_keymap defaults[KB_PROFILES]; /* built-in, for Vial's keymap reset */
static ik_vial vial;
static ik_store store;
static bool loaded;
static uint64_t changed_at;

#ifndef IK_EEPROM_WRITES
#define IK_EEPROM_WRITES 1 /* user's OK 2026-12-11, after two matching dumps (CAUTION.md) */
#endif
#define SAVE_DELAY_MS 500u
#define SETTINGS_DELAY_MS 2000u /* controls.md "Persistence": stepping through levels costs one write */
#define WP_PIN 7u /* PB7, EEPROM write protect (eeprom.md "Writing") */

static struct {
    uint16_t saves, failures;
    ik_ee_status last; /* of the last save's first failing chunk, or ok */
} save_stats;

/* eeprom.c hook: PB7 driven low (push-pull) for a write; otherwise an input with no pull, so AT+GPIO shows the
 * level the board gives it. */
void ik_ee_wp_low(int low)
{
    const ik_pin p = {PERIPH_GPIOB, WP_PIN, low ? GPIO_MODE_OUTPUT : GPIO_MODE_INPUT, 0, 0, GPIO_PULL_NONE, 0, 0};
    pin_config(&p);
}
static ik_keys keys;

/* Pointing stick (stick.md) and pointer motion (controls.md). Curve and its starting values: DECISIONS.md D-CURVE;
 * tunable live with AT+STICKTUNE (RAM only). */
void ps2_init(void);
static ik_stick stick;
static ik_pointer pointer;
static bool stick_started;
static const ik_pointer_params pointer_params = IK_POINTER_DEFAULTS;

static ik_pointer_cfg pointer_cfg(void)
{
    const ik_pointer_cfg c = {
        keys.stick, keys.accel, keys.layer_count[2] > 0, /* Scroll layer: layer 2 active */
        (keys.natural_scroll >> keys.profile) & 1u, (keys.natural_point >> keys.profile) & 1u,
    };
    return c;
}

/* The stick's tap is the virtual key (7,7) (stick.md, matrix.md): mappable; by default nothing, middle button with
 * Fn2. */
static void on_tap(bool down) { ik_keys_event(&keys, profiles, 7, 7, down); }

/* keymap.md "Storage": stored profiles from before a built-in default changed still hold the old built-in value;
 * only those entries take the new one. */
static void stored_defaults_upgrade(void)
{
    static const uint16_t tap_old[KM_LAYERS] = {0x0000, 0x0000, 0x0001, 0x0001}; /* before (7,7) existed */
    static const struct {
        uint8_t layer, row, col;
        uint16_t old;
    } fn_changes[] = {
        {1, 1, 10, 0x0048}, {1, 0, 0, 0x00a5}, /* Fn+P Pause, Fn+Esc system power */
        {2, 4, 4, 0x0001},  {2, 4, 6, 0x0001}, /* Fn2+英数/かな: transparent before Cmd+[ ] / buttons 4, 5 */
        {1, 1, 1, 0x0001},  {3, 1, 1, 0x7e28}, /* Pair: Fn+Ctrl+Q before, Fn+Q now (ikarosu) */
    };
    for (unsigned p = 0; p < KB_PROFILES; p++) {
        if (!store.valid[p])
            continue;
        bool untouched = true;
        for (unsigned l = 0; l < KM_LAYERS; l++)
            untouched = untouched && profiles[p][l][7][7] == tap_old[l];
        if (untouched)
            for (unsigned l = 0; l < KM_LAYERS; l++)
                profiles[p][l][7][7] = defaults[p][l][7][7];
        for (unsigned i = 0; i < sizeof fn_changes / sizeof fn_changes[0]; i++) {
            uint16_t *e = &profiles[p][fn_changes[i].layer][fn_changes[i].row][fn_changes[i].col];
            if (*e == fn_changes[i].old)
                *e = defaults[p][fn_changes[i].layer][fn_changes[i].row][fn_changes[i].col];
        }
    }
}

static void on_motion(int32_t x, int32_t y, uint64_t now)
{
    const ik_pointer_cfg c = pointer_cfg();
    ik_pointer_input(&pointer, &c, x, y, now);
}
static ik_settings settings_saved; /* what the EEPROM holds (or the defaults while it holds nothing) */
static ik_settings settings_seen;  /* the state at the last pass, to time the save from the last change */
static uint64_t settings_changed_at;
static uint16_t processed[DB_ROWS];
static bool was_mounted;

static struct {
    uint8_t kbd[KB_NKRO_REPORT_LEN]; /* last keyboard report sent, before take */
    uint8_t buttons;
    uint16_t consumer;
    uint8_t system;
} sent;

static struct {
    bool kbd, mouse, consumer, system;
} owed; /* resend regardless of change: after (re)configuration or a protocol switch */

static volatile bool protocol_changed;

static struct {
    bool request; /* a Vial request waits for processing */
    uint8_t req[VIAL_REPORT];
    bool reply;
    uint8_t rep[VIAL_REPORT];
} vial_io;

static struct {
    bool request; /* a tide request waits for processing */
    uint8_t req[TIDE_REPORT];
    bool reply; /* a reply waits for the endpoint */
    uint8_t rep[TIDE_REPORT];
} tide_io;

/* --------------------------------------------------------------------------------------- HID callbacks */

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t type, uint8_t *buf,
                               uint16_t len)
{
    (void)instance, (void)report_id, (void)type, (void)buf, (void)len;
    return 0; /* GET_REPORT is stalled; hosts read input reports from the interrupt endpoints */
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t type, const uint8_t *buf,
                           uint16_t len)
{
    (void)report_id;
    if (instance == HID_VIAL && type != HID_REPORT_TYPE_FEATURE) {
        if (len < VIAL_REPORT)
            return; /* shorter requests are ignored (ikarosu's Vial spec) */
        memcpy(vial_io.req, buf, VIAL_REPORT);
        vial_io.request = true;
        return;
    }
    if (instance != HID_TIDE || type == HID_REPORT_TYPE_FEATURE)
        return; /* keyboard LED reports: no indicator yet */
    memset(tide_io.req, 0, sizeof tide_io.req);
    memcpy(tide_io.req, buf, len < TIDE_REPORT ? len : TIDE_REPORT);
    tide_io.request = true; /* one at a time: a harness waits for each reply */
}

void tud_hid_set_protocol_cb(uint8_t instance, uint8_t protocol)
{
    (void)instance, (void)protocol;
    protocol_changed = true;
}

/* ------------------------------------------------------------------------------------- presence chord */

/* vial.md "Presence chord": A S D F held 2 s with every other key released, or DIP SW1 ON (keyboard/presence.c). */
static ik_presence presence;

static bool sw1_on(void)
{
    uint16_t now[DB_ROWS];
    matrix_snapshot(now);
    return now[6] & 1u;
}

static void presence_update(const uint16_t now[DB_ROWS])
{
    bool chord = (now[2] & 0x1Eu) == 0x1Eu; /* (2,1)-(2,4) */
    for (unsigned r = 0; chord && r < DB_ROWS; r++)
        for (unsigned c = 0; c < DB_COLS; c++)
            if (((now[r] >> c) & 1u) && ik_keys_scan_position_is_key(r, c) && !(r == 2 && c >= 1 && c <= 4))
                chord = false;
    ik_presence_update(&presence, platform_now_ms(), chord);
}

/* LED mode from the presence state (vial.md "Presence chord") and ANSI mode. */
static ik_led_mode presence_led_mode(int ansi)
{
    uint64_t t = platform_now_ms();
    return ik_led_mode_pick(ik_presence_conflict(&presence, t), ik_presence_granted(&presence, t),
                            presence.chord_since != 0, ik_presence_pending(&presence, t), ansi);
}

bool tide_port_presence(uint8_t request)
{
    uint8_t kind = request == 0x21 ? PR_TIDE_UNPAIR_ALL : PR_TIDE_PAIR; /* tide sub-commands 0x20 / 0x21 */
    return ik_presence_request(&presence, platform_now_ms(), kind, sw1_on());
}

uint64_t tide_port_now_ms(void) { return platform_now_ms(); }
int tide_port_random(uint8_t *out, unsigned n) { return platform_random(out, n); }
bool tide_port_refused(void) { return keys.ansi; }

/* ------------------------------------------------------------------------------------------------ task */

/* Stock's start-up pin setup that frees row 2 (PB13) before the first scan (pins.md "What stock sets up before the
 * first scan", matrix.md "Row 2 (PB13) held low"): PA13 push-pull low from start-up on, as stock holds it. Without
 * it PB13 reads low at idle and every row-2 key brings its whole column; with it PB13 idles high and the home row
 * types cleanly (hardware log 2026-12-11, DECISIONS.md D-PA13). */
#ifndef IK_STOCK_PA13
#define IK_STOCK_PA13 1
#endif

static void board_startup(void)
{
    ik_ee_wp_low(0);
#if IK_STOCK_PA13
    const ik_pin pa13 = {PERIPH_GPIOA, 13, GPIO_MODE_OUTPUT, 0, 0, GPIO_PULL_NONE, 0, 0};
    pin_config(&pa13);
    platform_delay_us(1000); /* let whatever it controls settle before the first scan */
#endif
}

void keyboard_init(void)
{
    board_startup();
    power_init(); /* PC5 from the start: the USB deadline counts only with VBUS (failsafe.md section 2) */
    ik_profiles_default(profiles);
    ik_profiles_default(defaults);
    ik_vial_init(&vial);
    ik_presence_init(&presence);
    ik_keys_init(&keys);
    memset(processed, 0, sizeof processed);
    tide_init();
    matrix_init();
    ps2_init(); /* stick unpowered, lines released; started from the keyboard task */
    ik_stick_init(&stick);
    ik_stick_tap_hook = on_tap;
    ik_pointer_init(&pointer, &pointer_params);
}

static void process_matrix(void)
{
    uint16_t now[DB_ROWS];
    matrix_snapshot(now);
    presence_update(now);
    for (unsigned r = 0; r < DB_ROWS; r++) {
        uint16_t diff = (uint16_t)(now[r] ^ processed[r]);
        for (unsigned c = 0; diff && c < DB_COLS; c++) {
            if (!(diff & (1u << c)))
                continue;
            diff &= (uint16_t)~(1u << c);
            if (!ik_keys_scan_position_is_key(r, c))
                continue;
            bool down = (now[r] >> c) & 1u;
            if (down && ik_bt_passkey_active(&bt)) { /* bluetooth.md "Passkey entry": digits go to the nRF52 */
                uint16_t kc = ik_keys_resolve(&keys, &profiles[keys.profile], r, c);
                if (kc <= 0xFF)
                    ik_bt_passkey_key(&bt, kc, platform_now_ms());
                passkey_swallowed[r] |= (uint16_t)(1u << c);
                continue;
            }
            if (!down && (passkey_swallowed[r] >> c) & 1u) {
                passkey_swallowed[r] &= (uint16_t)~(1u << c);
                continue;
            }
            ik_keys_event(&keys, profiles, r, c, down);
        }
        processed[r] = now[r];
    }
}

static int bit(const uint8_t *rep, unsigned u) { return (rep[1 + u / 8] >> (u % 8)) & 1; }

/* Tells tide which language keys changed between two reports, then leaves taken usages out. */
static void tide_filter(const uint8_t prev[KB_NKRO_REPORT_LEN], uint8_t r[KB_NKRO_REPORT_LEN])
{
    static const uint8_t lang[7] = {0x35, 0x8B, 0x8A, 0x88, 0x91, 0x90, 0x39};
    for (unsigned i = 0; i < 7; i++) {
        unsigned u = lang[i];
        if (bit(prev, u) != bit(r, u))
            tide_key_event((uint8_t)u, bit(r, u), r[0]);
    }
    for (unsigned i = 0; i < 7; i++)
        if (tide_takes(lang[i]))
            r[1 + lang[i] / 8] &= (uint8_t)~(1u << (lang[i] % 8));
}

static bool send_kbd_report(const uint8_t nkro[KB_NKRO_REPORT_LEN])
{
    uint8_t r[KB_NKRO_REPORT_LEN];
    memcpy(r, nkro, sizeof r);
    tide_filter(sent.kbd, r);
    bool ok;
    if (tud_hid_n_get_protocol(HID_KBD) == HID_PROTOCOL_BOOT) {
        uint8_t b[KB_BOOT_REPORT_LEN];
        ik_boot_from_nkro(r, b);
        ok = tud_hid_n_report(HID_KBD, 0, b, sizeof b);
    } else {
        ok = tud_hid_n_report(HID_KBD, 0, r, sizeof r);
    }
    if (ok)
        memcpy(sent.kbd, nkro, KB_NKRO_REPORT_LEN);
    return ok;
}

static void send_keyboard(void)
{
    if (!tud_hid_n_ready(HID_KBD))
        return;
    uint8_t r[KB_NKRO_REPORT_LEN];
    if (keys.q_n) { /* ordered reports first, one per pass */
        memcpy(r, keys.queue[keys.q_head], sizeof r);
        if (send_kbd_report(r))
            ik_keys_pop_report(&keys, r);
        return;
    }
    if (owed.kbd) {
        ik_keys_nkro_report(&keys, r);
        if (send_kbd_report(r))
            owed.kbd = false;
    }
}

/* One report per call on the shared interface: the endpoint carries one transfer at a time. Consumer and system
 * changes go first (rare), then the mouse: buttons and the stick's motion for the time since the last report. */
static void send_extra(void)
{
    if (!tud_hid_n_ready(HID_EXTRA))
        return;
    if (owed.consumer || keys.consumer != sent.consumer) {
        const uint16_t u = keys.consumer;
        if (tud_hid_n_report(HID_EXTRA, RID_CONSUMER, &u, sizeof u)) {
            sent.consumer = u;
            owed.consumer = false;
        }
        return;
    }
    if (owed.system || keys.system != sent.system) {
        const uint8_t v = keys.system;
        if (tud_hid_n_report(HID_EXTRA, RID_SYSTEM, &v, sizeof v)) {
            sent.system = v;
            owed.system = false;
        }
        return;
    }
    uint8_t buttons = ik_keys_buttons(&keys);
    const ik_pointer_cfg c = pointer_cfg();
    ik_pointer_out o;
    bool moved = ik_pointer_tick(&pointer, &c, platform_now_ms(), &o);
    if (owed.mouse || buttons != sent.buttons || moved) {
        const uint8_t m[5] = {buttons, (uint8_t)o.x, (uint8_t)o.y, (uint8_t)o.wheel, (uint8_t)o.pan};
        if (tud_hid_n_report(HID_EXTRA, RID_MOUSE, m, sizeof m)) {
            sent.buttons = buttons;
            owed.mouse = false;
        }
    }
}

static void tide_task(void)
{
    tide_poll();
    if (tide_io.request && !tide_io.reply) {
        tide_io.request = false;
        tide_io.reply = tide_request(tide_io.req, tide_io.rep);
    }
    if (!tud_hid_n_ready(HID_TIDE))
        return;
    if (tide_io.reply) {
        if (tud_hid_n_report(HID_TIDE, 0, tide_io.rep, TIDE_REPORT))
            tide_io.reply = false;
        return;
    }
    uint8_t ev[TIDE_REPORT];
    if (!tide_io.request && tide_next_event(ev)) /* one event per pass, only while no reply waits */
        (void)tud_hid_n_report(HID_TIDE, 0, ev, TIDE_REPORT);
}

static void vial_task(void)
{
    uint64_t now = platform_now_ms();
    ik_vial_tick(&vial, &presence, now);
    if (vial_io.request && !vial_io.reply) {
        vial_io.request = false;
        uint8_t before = vial.changed;
        const ik_vial_env env = {now, sw1_on(), profiles, defaults, keys.profile, 1};
        vial_io.reply = ik_vial_request(&vial, &presence, &env, vial_io.req, vial_io.rep);
        if (vial.changed != before)
            changed_at = now;
        if (vial.bootloader) {
            platform_delay_us(20000);
            ik_enter_updater(); /* vial.md: the bootloader jump enters PFU's updater */
        }
    }
    if (vial_io.reply && tud_hid_n_ready(HID_VIAL) && tud_hid_n_report(HID_VIAL, 0, vial_io.rep, VIAL_REPORT))
        vial_io.reply = false;
}

/* ------------------------------------------------------------------------------- Bluetooth and output */

bool keyboard_vbus(void) { return power_vbus(); }

/* Controls 0-9 and 40 (bluetooth.md "Controls", power.md "Battery display"). */
static void controls_task(uint64_t now)
{
    unsigned req = keys.control_req;
    if (!req)
        return;
    keys.control_req = 0;
    unsigned i = req - 1u;
    if (i == CK_USB) {
        ik_bt_select(&bt, 0, now);
        out_show = 1, out_show_from = now;
    } else if (i >= CK_BT_1 && i <= CK_BT_4) {
        ik_bt_select(&bt, i - CK_BT_1 + 1u, now);
        out_show = (uint8_t)(i - CK_BT_1 + 2u), out_show_from = now;
    } else if ((i >= CK_PAIR_1 && i <= CK_PAIR_4) || i == CK_PAIR) {
        unsigned n = i == CK_PAIR ? 0u : i - CK_PAIR_1 + 1u;
        out_show = 0;
        if (ik_bt_pair(&bt, n, now))
            battery_show_until = now + BATTERY_SHOW_MS; /* refused on a very low battery: show it */
    } else if (i == CK_BATTERY) {
        power_measure_request();
        battery_show_until = now + BATTERY_SHOW_MS;
    }
}

/* While the output is Bluetooth: USB gets everything released once (bluetooth.md "Controls"). */
static void usb_release(void)
{
    static const uint8_t zero_kbd[KB_NKRO_REPORT_LEN];
    if (memcmp(sent.kbd, zero_kbd, sizeof zero_kbd) && tud_hid_n_ready(HID_KBD)) {
        if (send_kbd_report(zero_kbd))
            memset(sent.kbd, 0, sizeof sent.kbd);
    }
    if (!tud_hid_n_ready(HID_EXTRA))
        return;
    if (sent.consumer) {
        const uint16_t u = 0;
        if (tud_hid_n_report(HID_EXTRA, RID_CONSUMER, &u, sizeof u))
            sent.consumer = 0;
    } else if (sent.system) {
        const uint8_t v = 0;
        if (tud_hid_n_report(HID_EXTRA, RID_SYSTEM, &v, sizeof v))
            sent.system = 0;
    } else if (sent.buttons) {
        const uint8_t m[5] = {0};
        if (tud_hid_n_report(HID_EXTRA, RID_MOUSE, m, sizeof m))
            sent.buttons = 0;
    }
}

/* Reports to the current slot: ordered keyboard reports first, then the current state (sent only on change). */
static void bt_send(uint64_t now)
{
    uint8_t r[KB_NKRO_REPORT_LEN];
    while (keys.q_n) {
        memcpy(r, keys.queue[keys.q_head], sizeof r);
        if (!ik_bt_keyboard(&bt, r, sizeof r, now))
            return;
        ik_keys_pop_report(&keys, r);
    }
    ik_keys_nkro_report(&keys, r);
    (void)ik_bt_keyboard(&bt, r, sizeof r, now);
    ik_bt_consumer(&bt, keys.consumer);
    ik_bt_system(&bt, keys.system ? (uint16_t)(0x80u + keys.system) : 0u); /* 0x81 power down, 0x82 sleep, 0x83 wake */
    const ik_pointer_cfg c = pointer_cfg();
    ik_pointer_out o;
    if (!ik_pointer_tick(&pointer, &c, now, &o))
        o.x = o.y = o.wheel = o.pan = 0;
    ik_bt_mouse(&bt, ik_keys_buttons(&keys), o.x, o.y, o.wheel, o.pan, now);
}

static void bt_task(uint64_t now)
{
    if (!bt_started) { /* bluetooth.md "Start-up": after USB, the watchdog and the matrix are running */
        bt_started = true;
        bt_hw_init();
        ik_bt_init(&bt, now);
    }
    power_task(now);
    ik_bt_battery(&bt, power_vbus(), power_batt_cv());
    bt_hw_poll(&bt, now);
    controls_task(now);
    ik_bt_step(&bt, now);
}

static ik_led_mode led_mode(uint64_t now, unsigned *arg, uint64_t *ms)
{
    *ms = now;
    ik_led_mode m = presence_led_mode(keys.ansi);
    *arg = 0;
    if (m != LED_OFF && m != LED_ANSI)
        return m; /* presence patterns first */
    if (now < battery_show_until) {
        *arg = (unsigned)ik_batt_band(power_vbus(), power_batt_cv());
        return LED_BATTERY;
    }
    if (out_show) {
        uint64_t t = now - out_show_from;
        if (t < (out_show == 1 ? OUT_USB_SHOW_MS : OUT_BT_SHOW_MS)) {
            *ms = t;
            *arg = out_show == 1 ? 0u : out_show - 1u;
            return out_show == 1 ? LED_OUT_USB : LED_OUT_BT;
        }
        out_show = 0;
    }
    if (bt.output && bt.pairing) {
        *arg = bt.output;
        return LED_BT_PAIRING;
    }
    if (bt.output && bt.connected && now - bt.connected_at < BT_CONNECTED_SHOW_MS) {
        *arg = bt.output;
        return LED_BT_CONNECTED;
    }
    return m;
}

static ik_settings settings_now(void)
{
    const ik_settings c = {keys.pads, keys.stick, keys.accel, keys.natural_scroll, keys.natural_point};
    return c;
}

static bool settings_equal(const ik_settings *a, const ik_settings *b)
{
    return a->pads == b->pads && a->stick == b->stick && a->accel == b->accel &&
           a->natural_scroll == b->natural_scroll && a->natural_point == b->natural_point;
}

static void settings_load(void)
{
    ik_settings st;
    if (ik_settings_load(&st) == 0) {
        keys.pads = st.pads;
        keys.stick = st.stick;
        keys.accel = st.accel;
        keys.natural_scroll = st.natural_scroll;
        keys.natural_point = st.natural_point;
    }
    settings_saved = settings_seen = settings_now(); /* missing record: defaults, no write until a change */
}

/* Writes the control settings 2 s after the last change (controls.md "Persistence"). */
static void settings_task(void)
{
    ik_settings now = settings_now();
    if (!settings_equal(&now, &settings_seen)) {
        settings_seen = now;
        settings_changed_at = platform_now_ms();
    }
    if (settings_equal(&now, &settings_saved) || platform_now_ms() - settings_changed_at < SETTINGS_DELAY_MS)
        return;
    if (console_lease_remaining_ms() || ik_i2c_in_use())
        return;
#if IK_EEPROM_WRITES
    if (ik_ee_stopped())
        return;
    if (ik_settings_save(&now) == 0) {
        save_stats.saves++;
        save_stats.last = IK_EE_OK;
    } else {
        save_stats.failures++;
        save_stats.last = ik_ee_stopped() ? ik_ee_stop_reason() : IK_EE_VERIFY;
    }
#endif
    settings_saved = now; /* one attempt per change, so a failing part is not written in a loop */
}

/* Saves changed profiles 500 ms after the last change (keymap.md "Storage"). With writes off the change stays in
 * RAM until power-off. */
static void save_task(void)
{
    if (!vial.changed || platform_now_ms() - changed_at < SAVE_DELAY_MS)
        return;
    /* Not while the console holds the bus, nor from a wait inside a transfer (port_poll runs this task). */
    if (console_lease_remaining_ms() || ik_i2c_in_use())
        return;
    for (unsigned p = 0; p < KB_PROFILES; p++) {
        if (!(vial.changed & (1u << p)))
            continue;
        vial.changed &= (uint8_t)~(1u << p);
#if IK_EEPROM_WRITES
        if (ik_ee_stopped())
            return;
        if (ik_store_save(&store, p, &profiles[p]) == 0) {
            save_stats.saves++;
            save_stats.last = IK_EE_OK;
        } else {
            save_stats.failures++;
            save_stats.last = ik_ee_stopped() ? ik_ee_stop_reason() : IK_EE_VERIFY;
        }
#endif
        return; /* one profile per pass */
    }
}

void keyboard_task(void)
{
    static bool busy; /* EEPROM reads poll the system from inside; don't re-enter */
    if (busy)
        return;
    busy = true;
    if (!loaded && !ik_i2c_in_use()) {
        loaded = true;
        ik_store_load(&store, profiles); /* stored profiles over the built-in ones */
        stored_defaults_upgrade();
        settings_load();
    }
    process_matrix();
    uint64_t now = platform_now_ms();
    if (!stick_started) { /* USB and the watchdog are up by the first keyboard pass (stick.md "Ours", step 2) */
        stick_started = true;
        ik_stick_start(&stick, now);
    }
    ik_stick_step(&stick, now, on_motion);
    bt_task(now);
    unsigned led_arg;
    uint64_t led_ms;
    ik_led_mode lm = led_mode(now, &led_arg, &led_ms);
    leds_task(led_ms, lm, led_arg);
    bool mounted = tud_mounted();
    if (mounted && !was_mounted)
        owed.kbd = owed.mouse = owed.consumer = owed.system = true;
    was_mounted = mounted;
    if (protocol_changed) {
        protocol_changed = false;
        owed.kbd = true;
    }
    bool usb_out = !ik_bt_output_is_bt(&bt);
    if (mounted) {
        if (usb_out) {
            send_keyboard();
            send_extra();
        } else {
            usb_release();
        }
        tide_task();
        vial_task();
    }
    if (!usb_out)
        bt_send(now);
    if ((usb_out && !mounted) || (!usb_out && !ik_bt_ready(&bt))) {
        ik_pointer_stop(&pointer); /* no host to take motion: nothing accumulates (stick.md "Sleep, suspend") */
        if (usb_out)
            while (keys.q_n) { /* no host: ordered reports would be stale */
                uint8_t r[KB_NKRO_REPORT_LEN];
                ik_keys_pop_report(&keys, r);
            }
    }
    save_task();
    settings_task();
    busy = false;
}

void port_controls(port_controls_t *c)
{
    c->pads = keys.pads;
    c->stick = keys.stick;
    c->accel = keys.accel;
    c->profile = (uint8_t)(keys.profile + 1u);
    c->ansi = keys.ansi;
    c->natural_scroll = (keys.natural_scroll >> keys.profile) & 1u;
    c->natural_pointing = (keys.natural_point >> keys.profile) & 1u;
}

/* AT+STICKINFO, AT+STICKRAW, AT+STICKRESET (stick.md "Console") */
void port_stick_info(port_stick_t *o)
{
    o->state = ik_stick_state_name(stick.state);
    o->id = stick.id;
    o->attempts = stick.total_attempts;
    o->packets = stick.packets;
    o->dropped = stick.dropped;
    o->errors = stick_hw_frame_errors();
    o->interval_ms = ik_stick_interval_ms(&stick);
    o->max_m = stick.max_m;
    stick.max_m = 0;
    o->edges = stick_hw_edges();
    o->bytes = stick_hw_bytes();
    o->send_fail = stick_hw_send_fail();
    o->fail = ik_stick_fail_name(stick.fail);
    o->fail_byte = stick.fail_byte;
    o->last_byte = stick.last_byte;
    o->seen = stick.seen;
    o->seen_n = stick.seen_n;
    o->taps = stick.taps;
}

static struct {
    int16_t dx[32], dy[32];
    unsigned head, tail;
} raw;

static void raw_hook(int32_t dx, int32_t dy)
{
    unsigned next = (raw.head + 1u) % 32u;
    if (next == raw.tail)
        return; /* full: dropped */
    raw.dx[raw.head] = (int16_t)dx, raw.dy[raw.head] = (int16_t)dy;
    raw.head = next;
}

void port_stick_raw(int on)
{
    raw.head = raw.tail = 0;
    ik_stick_raw_hook = on ? raw_hook : 0;
}

int port_stick_raw_get(int *dx, int *dy)
{
    if (raw.tail == raw.head)
        return 0;
    *dx = raw.dx[raw.tail], *dy = raw.dy[raw.tail];
    raw.tail = (raw.tail + 1u) % 32u;
    return 1;
}

void port_stick_reset(void) { ik_stick_reinit(&stick, platform_now_ms()); }

const char *const port_tune_names[PORT_TUNE_N] = {"FS",   "M",  "DZ",    "FINE", "EXP",   "KNEE",  "WIDTH",
                                                  "SM",   "HOLD", "SDZ", "SFINE", "SEXP", "SKNEE", "SWIDTH"};

void port_stick_tune_get(uint32_t v[PORT_TUNE_N])
{
    const ik_pointer_params *p = &pointer.p;
    const uint32_t x[PORT_TUNE_N] = {(uint32_t)p->full_scale, (uint32_t)p->top_speed, p->dz, p->fine, p->fine_exp,
                                     p->knee, p->width, p->s_top, p->hold_ms, p->s_dz, p->s_fine, p->s_exp,
                                     p->s_knee, p->s_width};
    memcpy(v, x, sizeof x);
}

int port_stick_tune_set(const uint32_t v[PORT_TUNE_N])
{
    for (unsigned i = 0; i < PORT_TUNE_N; i++)
        if (v[i] > 65535u)
            return -1;
    const ik_pointer_params p = {(int32_t)v[0], (int32_t)v[1], (uint16_t)v[2],  (uint16_t)v[3],  (uint16_t)v[4],
                                 (uint16_t)v[5], (uint16_t)v[6], (uint16_t)v[7],  (uint16_t)v[8],  (uint16_t)v[9],
                                 (uint16_t)v[10], (uint16_t)v[11], (uint16_t)v[12], (uint16_t)v[13]};
    return ik_pointer_set_params(&pointer, &p);
}

void port_stick_tune_default(void) { (void)ik_pointer_set_params(&pointer, &pointer_params); }

/* AT+STORE (console.md) */
void port_store(port_store_t *o)
{
    o->writes = IK_EEPROM_WRITES;
    o->stopped = ik_ee_stopped();
    o->stop_reason = ik_ee_status_text(ik_ee_stop_reason());
    o->last = ik_ee_status_text(save_stats.last);
    o->saves = save_stats.saves;
    o->failures = save_stats.failures;
    o->load_error = store.load_error;
    for (unsigned p = 0; p < 4; p++) {
        o->valid[p] = store.valid[p];
        o->slot[p] = store.slot[p];
        o->gen[p] = store.gen[p];
    }
    o->pending = vial.changed;
}

/* AT+EEWRITE (console.md): gated by the presence chord (DIP SW1 ON grants at once). */
int port_ee_write(uint16_t off, const uint8_t *data, unsigned n)
{
    if (!ik_presence_request(&presence, platform_now_ms(), PR_EEWRITE, sw1_on()))
        return IK_EE_PRESENCE;
    return (int)ik_ee_write(off, data, n);
}

/* ---------------------------------------------------------------------- console: Bluetooth and power */

void port_bt_stat(port_bt_t *o)
{
    static const char *const outputs[5] = {"USB", "BT1", "BT2", "BT3", "BT4"};
    o->present = bt.present;
    o->version = bt.version[0] ? bt.version : "none";
    o->output = outputs[bt.output <= 4 ? bt.output : 0];
    if (!bt.output)
        o->link = bt.connected ? "connected" : bt.advertising ? "advertising" : "idle";
    else if (bt.pairing)
        o->link = "pairing";
    else if (bt.connected)
        o->link = "connected";
    else if (bt.mask >= 0 && !((bt.mask >> (bt.output - 1)) & 1))
        o->link = "notpaired";
    else
        o->link = bt.advertising ? "advertising" : "idle";
    o->mask = bt.mask;
    o->passkey = bt.passkey;
    o->rx_frames = bt.rx_frames;
    o->rx_dropped = bt.rx_dropped;
    o->rx_errors = bt.rx_errors;
    o->cmd_timeouts = bt.cmd_timeouts;
}

int port_bt_addr(uint8_t a[6])
{
    if (!bt.present)
        return -1;
    memcpy(a, bt.addr, 6);
    return 0;
}

int port_bt_op_run(port_bt_op op, unsigned n)
{
    uint64_t now = platform_now_ms();
    switch (op) {
    case PORT_BT_SELECT:
        ik_bt_select(&bt, n, now);
        return 0;
    case PORT_BT_PAIR:
        return ik_bt_pair(&bt, n, now);
    case PORT_BT_UNPAIR:
        if (!bt.present)
            return -1;
        ik_bt_unpair(&bt, n);
        return 0;
    case PORT_BT_RSSI:
        if (!bt.present)
            return -1;
        ik_bt_rssi_query(&bt);
        return 0;
    }
    return -1;
}

int port_bt_rssi(int *dbm)
{
    *dbm = bt.rssi;
    return bt.rssi_valid;
}

void port_power(port_power_t *o)
{
    static const char *const bands[5] = {"verylow", "low", "mid", "full", "usb"};
    uint16_t cv = power_batt_cv();
    o->vbus = power_vbus();
    o->have = cv != 0;
    o->cv = cv;
    o->m = power_batt_m();
    o->band = bands[ik_batt_band(power_vbus(), cv)];
    o->age_ms = cv ? (uint32_t)(platform_now_ms() - power_batt_at()) : 0u;
}

void port_power_measure(void) { power_measure_request(); }

/*
 * Keyboard firmware USB function (1209:494C) and the glue from matrix to HID reports and bada-tide.
 *
 * Interfaces (DECISIONS.md, D-HID):
 *   0    HID keyboard, boot subclass: NKRO bitmap in report protocol, the 8-byte boot report in boot protocol
 *   1    HID with report IDs: 1 mouse (thumb buttons), 2 consumer control, 3 system control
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
#include "tusb.h"

void matrix_init(void);

#define IK_USB_VID 0x1209
#define IK_USB_PID 0x494C

enum { ITF_KBD, ITF_EXTRA, ITF_TIDE, ITF_CDC_COMM, ITF_CDC_DATA };
enum { HID_KBD, HID_EXTRA, HID_TIDE }; /* TinyUSB HID instances, in interface order */
enum { RID_MOUSE = 1, RID_CONSUMER = 2, RID_SYSTEM = 3 };

#define EP_KBD 0x81
#define EP_EXTRA 0x82
#define EP_TIDE_OUT 0x03
#define EP_TIDE_IN 0x83
#define EP_CDC_NOTIFY 0x84
#define EP_CDC_OUT 0x05
#define EP_CDC_IN 0x85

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

const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance)
{
    return instance == HID_KBD ? desc_kbd : instance == HID_EXTRA ? desc_extra : desc_tide;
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
                                 TIDE_REPORT, 1)

#define LEN_HID_ONLY (TUD_CONFIG_DESC_LEN + 2 * TUD_HID_DESC_LEN + TUD_HID_INOUT_DESC_LEN)
#define LEN_WITH_CDC (LEN_HID_ONLY + TUD_CDC_DESC_LEN)

static const uint8_t config_hid_only[] = {
    TUD_CONFIG_DESCRIPTOR(1, 3, 0, LEN_HID_ONLY, 0x00, 100),
    HID_PART,
};

static const uint8_t config_with_cdc[] = {
    TUD_CONFIG_DESCRIPTOR(1, 5, 0, LEN_WITH_CDC, 0x00, 100),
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
    case STR_SERIAL:
        platform_uid_hex(serial);
        for (n = 0; n < 24; n++)
            string_buf[1 + n] = (uint8_t)serial[n];
        break;
    default:
        return NULL;
    }
    string_buf[0] = (uint16_t)(TUSB_DESC_STRING << 8 | (2u * n + 2u));
    return string_buf;
}

/* ------------------------------------------------------------------------------------------------ state */

static ik_keymap profiles[KB_PROFILES]; /* RAM: Vial will edit these */
static ik_keys keys;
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

/* vial.md "Presence chord": A S D F held 2 s with every other key released, or DIP SW1 ON. */
#define CHORD_MS 2000u
#define PENDING_MS 15000u
#define GRANT_MS 10000u

static struct {
    uint64_t chord_since; /* 0 = chord not held */
    uint8_t pending, granted;
    uint64_t pending_until, granted_until, refused_until;
} presence;

static bool sw1_on(const uint16_t now[DB_ROWS]) { return now[6] & 1u; }

static void presence_update(const uint16_t now[DB_ROWS])
{
    bool chord = (now[2] & 0x1Eu) == 0x1Eu; /* (2,1)-(2,4) */
    for (unsigned r = 0; chord && r < DB_ROWS; r++)
        for (unsigned c = 0; c < DB_COLS; c++)
            if (((now[r] >> c) & 1u) && ik_keys_scan_position_is_key(r, c) && !(r == 2 && c >= 1 && c <= 4))
                chord = false;
    uint64_t t = platform_now_ms();
    if (!chord) {
        presence.chord_since = 0;
        return;
    }
    if (!presence.chord_since)
        presence.chord_since = t ? t : 1;
    if (t - presence.chord_since >= CHORD_MS && presence.pending && t < presence.pending_until) {
        presence.granted = presence.pending;
        presence.granted_until = t + GRANT_MS;
        presence.pending = 0;
    }
}

/* LED mode from the presence state (vial.md "Presence chord") and ANSI mode. */
static ik_led_mode presence_led_mode(int ansi)
{
    uint64_t t = platform_now_ms();
    int conflict = t < presence.refused_until;
    int granted = presence.granted && t < presence.granted_until;
    int pending = presence.pending && t < presence.pending_until;
    int chord = presence.chord_since != 0;
    return ik_led_mode_pick(conflict, granted, chord, pending, ansi);
}

bool tide_port_presence(uint8_t request)
{
    uint16_t now[DB_ROWS];
    matrix_snapshot(now);
    if (sw1_on(now))
        return true;
    uint64_t t = platform_now_ms();
    if (t < presence.refused_until)
        return false;
    if (presence.granted == request && t < presence.granted_until) {
        presence.granted = 0; /* once */
        return true;
    }
    bool other = (presence.pending && presence.pending != request && t < presence.pending_until) ||
                 (presence.granted && presence.granted != request && t < presence.granted_until);
    if (other) { /* a second, different request refuses both */
        presence.pending = presence.granted = 0;
        presence.refused_until = t + PENDING_MS;
        return false;
    }
    presence.pending = request;
    presence.pending_until = t + PENDING_MS;
    return false;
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
#if IK_STOCK_PA13
    const ik_pin pa13 = {PERIPH_GPIOA, 13, GPIO_MODE_OUTPUT, 0, 0, GPIO_PULL_NONE, 0, 0};
    pin_config(&pa13);
    platform_delay_us(1000); /* let whatever it controls settle before the first scan */
#endif
}

void keyboard_init(void)
{
    board_startup();
    ik_profiles_default(profiles);
    ik_keys_init(&keys);
    memset(processed, 0, sizeof processed);
    tide_init();
    matrix_init();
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
            if (ik_keys_scan_position_is_key(r, c))
                ik_keys_event(&keys, profiles, r, c, (now[r] >> c) & 1u);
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

/* One report per call on the shared interface: the endpoint carries one transfer at a time. */
static void send_extra(void)
{
    if (!tud_hid_n_ready(HID_EXTRA))
        return;
    uint8_t buttons = ik_keys_buttons(&keys);
    if (owed.mouse || buttons != sent.buttons) {
        const uint8_t m[5] = {buttons, 0, 0, 0, 0}; /* buttons, x, y, wheel, pan */
        if (tud_hid_n_report(HID_EXTRA, RID_MOUSE, m, sizeof m)) {
            sent.buttons = buttons;
            owed.mouse = false;
        }
        return;
    }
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

void keyboard_task(void)
{
    process_matrix();
    leds_task(platform_now_ms(), presence_led_mode(keys.ansi));
    bool mounted = tud_mounted();
    if (mounted && !was_mounted)
        owed.kbd = owed.mouse = owed.consumer = owed.system = true;
    was_mounted = mounted;
    if (protocol_changed) {
        protocol_changed = false;
        owed.kbd = true;
    }
    if (!mounted)
        return;
    send_keyboard();
    send_extra();
    tide_task();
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

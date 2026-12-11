/*
 * Keyboard firmware USB function (1209:494C) and the glue from matrix to HID reports.
 *
 * Interfaces (DECISIONS.md, D-HID):
 *   0  HID keyboard, boot subclass: N-key-rollover bitmap in report protocol, the 8-byte boot report in boot
 *      protocol
 *   1  HID with report IDs: 1 mouse (thumb buttons), 2 consumer control, 3 system control
 *   2,3 CDC-ACM diagnostic console, only when DIP SW2 was ON at start-up (console.md, matrix.md)
 * Vial's raw HID interface (vial.md) comes with the Vial flash.
 */
#include <string.h>

#include "../platform/platform.h"
#include "debounce.h"
#include "keyboard.h"
#include "keymap.h"
#include "keys.h"
#include "tusb.h"

void matrix_init(void);

#define IK_USB_VID 0x1209
#define IK_USB_PID 0x494C

enum { ITF_KBD, ITF_EXTRA, ITF_CDC_COMM, ITF_CDC_DATA };
enum { HID_KBD, HID_EXTRA }; /* TinyUSB HID instances, in interface order */
enum { RID_MOUSE = 1, RID_CONSUMER = 2, RID_SYSTEM = 3 };

#define EP_KBD 0x81
#define EP_EXTRA 0x82
#define EP_CDC_NOTIFY 0x83
#define EP_CDC_OUT 0x04
#define EP_CDC_IN 0x84

/* ------------------------------------------------------------------------------------------- descriptors */

/* Report protocol: modifiers byte, then one bit per keyboard usage 0x00-0xA7 (21 bytes); LED output report. */
static const uint8_t desc_kbd[] = {
    0x05, 0x01,       /* Usage Page (Generic Desktop) */
    0x09, 0x06,       /* Usage (Keyboard) */
    0xA1, 0x01,       /* Collection (Application) */
    0x05, 0x07,       /*   Usage Page (Keyboard/Keypad) */
    0x19, 0xE0,       /*   Usage Minimum (Left Control) */
    0x29, 0xE7,       /*   Usage Maximum (Right GUI) */
    0x15, 0x00,       /*   Logical Minimum (0) */
    0x25, 0x01,       /*   Logical Maximum (1) */
    0x75, 0x01,       /*   Report Size (1) */
    0x95, 0x08,       /*   Report Count (8) */
    0x81, 0x02,       /*   Input (Data, Variable, Absolute): modifiers */
    0x19, 0x00,       /*   Usage Minimum (0) */
    0x29, KB_USAGE_MAX, /* Usage Maximum (0xA7) */
    0x95, (KB_USAGE_MAX + 1), /* Report Count (168) */
    0x81, 0x02,       /*   Input (Data, Variable, Absolute): key bitmap */
    0x05, 0x08,       /*   Usage Page (LEDs) */
    0x19, 0x01,       /*   Usage Minimum (Num Lock) */
    0x29, 0x05,       /*   Usage Maximum (Kana) */
    0x95, 0x05,       /*   Report Count (5) */
    0x91, 0x02,       /*   Output (Data, Variable, Absolute) */
    0x95, 0x01,       /*   Report Count (1) */
    0x75, 0x03,       /*   Report Size (3) */
    0x91, 0x01,       /*   Output (Constant): padding */
    0xC0,             /* End Collection */
};

static const uint8_t desc_extra[] = {
    TUD_HID_REPORT_DESC_MOUSE(HID_REPORT_ID(RID_MOUSE)),
    TUD_HID_REPORT_DESC_CONSUMER(HID_REPORT_ID(RID_CONSUMER)),
    TUD_HID_REPORT_DESC_SYSTEM_CONTROL(HID_REPORT_ID(RID_SYSTEM)),
};

const uint8_t *tud_hid_descriptor_report_cb(uint8_t instance)
{
    return instance == HID_KBD ? desc_kbd : desc_extra;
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
        TUD_HID_DESCRIPTOR(ITF_EXTRA, 0, HID_ITF_PROTOCOL_NONE, sizeof(desc_extra), EP_EXTRA, 16, 1)

#define LEN_HID_ONLY (TUD_CONFIG_DESC_LEN + 2 * TUD_HID_DESC_LEN)
#define LEN_WITH_CDC (LEN_HID_ONLY + TUD_CDC_DESC_LEN)

static const uint8_t config_hid_only[] = {
    TUD_CONFIG_DESCRIPTOR(1, 2, 0, LEN_HID_ONLY, 0x00, 100),
    HID_PART,
};

static const uint8_t config_with_cdc[] = {
    TUD_CONFIG_DESCRIPTOR(1, 4, 0, LEN_WITH_CDC, 0x00, 100),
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

/* --------------------------------------------------------------------------------------- HID callbacks */

uint16_t tud_hid_get_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t type, uint8_t *buf,
                               uint16_t len)
{
    (void)instance, (void)report_id, (void)type, (void)buf, (void)len;
    return 0; /* GET_REPORT is stalled; hosts read input reports from the interrupt endpoint */
}

void tud_hid_set_report_cb(uint8_t instance, uint8_t report_id, hid_report_type_t type, const uint8_t *buf,
                           uint16_t len)
{
    (void)instance, (void)report_id, (void)type, (void)buf, (void)len; /* lock LEDs: no indicator yet */
}

static volatile bool resend; /* protocol changed or host (re)configured: send the current state again */

void tud_hid_set_protocol_cb(uint8_t instance, uint8_t protocol)
{
    (void)instance, (void)protocol;
    resend = true;
}

/* ------------------------------------------------------------------------------------------------ task */

static ik_keys keys;
static uint16_t processed[DB_ROWS];
static bool was_mounted;

static struct {
    uint8_t kbd[KB_NKRO_REPORT_LEN];
    uint8_t boot[KB_BOOT_REPORT_LEN];
    uint8_t buttons;
    uint16_t consumer;
    uint8_t system;
} sent;

void keyboard_init(void)
{
    ik_keys_init(&keys);
    memset(processed, 0, sizeof processed);
    matrix_init();
}

static void process_matrix(void)
{
    uint16_t now[DB_ROWS];
    matrix_snapshot(now);
    for (unsigned r = 0; r < DB_ROWS; r++) {
        uint16_t diff = (uint16_t)(now[r] ^ processed[r]);
        for (unsigned c = 0; diff && c < DB_COLS; c++) {
            if (!(diff & (1u << c)))
                continue;
            diff &= (uint16_t)~(1u << c);
            if (ik_keys_scan_position_is_key(r, c))
                ik_keys_event(&keys, &ik_default_keymap, r, c, (now[r] >> c) & 1u);
        }
        processed[r] = now[r];
    }
}

/* Reports owed to the host regardless of change: after (re)configuration or a protocol switch. Cleared only when
 * the report has actually been queued, so a busy endpoint cannot lose them. */
static struct {
    bool kbd, mouse, consumer, system;
} owed;

static void send_keyboard(void)
{
    if (!tud_hid_n_ready(HID_KBD))
        return;
    if (tud_hid_n_get_protocol(HID_KBD) == HID_PROTOCOL_BOOT) {
        uint8_t r[KB_BOOT_REPORT_LEN];
        ik_keys_boot_report(&keys, r);
        if ((owed.kbd || memcmp(r, sent.boot, sizeof r)) && tud_hid_n_report(HID_KBD, 0, r, sizeof r)) {
            memcpy(sent.boot, r, sizeof r);
            owed.kbd = false;
        }
    } else {
        uint8_t r[KB_NKRO_REPORT_LEN];
        ik_keys_nkro_report(&keys, r);
        if ((owed.kbd || memcmp(r, sent.kbd, sizeof r)) && tud_hid_n_report(HID_KBD, 0, r, sizeof r)) {
            memcpy(sent.kbd, r, sizeof r);
            owed.kbd = false;
        }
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

void keyboard_task(void)
{
    process_matrix();
    bool mounted = tud_mounted();
    if (mounted && !was_mounted) /* a fresh configuration knows nothing of keys already held */
        owed.kbd = owed.mouse = owed.consumer = owed.system = true;
    was_mounted = mounted;
    if (resend) {
        resend = false;
        owed.kbd = true;
    }
    if (!mounted)
        return;
    send_keyboard();
    send_extra();
}

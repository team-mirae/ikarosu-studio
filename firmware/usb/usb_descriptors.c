/* USB descriptors of the diagnostic image: 1209:494B, CDC-ACM, bus-powered 100 mA, no remote wake-up
 * (docs/spec/console.md "USB identity"). */
#include "tusb.h"

#include "../platform/platform.h"

#define IK_USB_VID 0x1209
#define IK_USB_PID 0x494B /* diagnostic image; the keyboard firmware will be 0x494C */

enum { STR_LANG, STR_MANUFACTURER, STR_PRODUCT, STR_SERIAL };

static const tusb_desc_device_t device = {
    .bLength = sizeof(tusb_desc_device_t),
    .bDescriptorType = TUSB_DESC_DEVICE,
    .bcdUSB = 0x0200,
    /* CDC needs two interfaces bound by an interface association: miscellaneous class, IAD protocol */
    .bDeviceClass = TUSB_CLASS_MISC,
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

enum { ITF_CDC_COMM, ITF_CDC_DATA, ITF_COUNT };
#define EP_CDC_NOTIFY 0x81
#define EP_CDC_OUT 0x02
#define EP_CDC_IN 0x82
#define CONFIG_LEN (TUD_CONFIG_DESC_LEN + TUD_CDC_DESC_LEN)

static const uint8_t configuration[] = {
    /* bus-powered (no self-power, no remote wake-up), 100 mA */
    TUD_CONFIG_DESCRIPTOR(1, ITF_COUNT, 0, CONFIG_LEN, 0x00, 100),
    TUD_CDC_DESCRIPTOR(ITF_CDC_COMM, 0, EP_CDC_NOTIFY, 8, EP_CDC_OUT, EP_CDC_IN, 64),
};

const uint8_t *tud_descriptor_configuration_cb(uint8_t index)
{
    (void)index;
    return configuration;
}

static uint16_t string_buf[1 + 32];

const uint16_t *tud_descriptor_string_cb(uint8_t index, uint16_t langid)
{
    (void)langid;
    static const char *const fixed[] = {
        [STR_MANUFACTURER] = "ikarosu-studio",
        [STR_PRODUCT] = "HHKB Studio diagnostic",
    };
    char serial[25];
    const char *s;
    unsigned n = 0;

    switch (index) {
    case STR_LANG:
        string_buf[1] = 0x0409; /* English (US) */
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
        platform_uid_hex(serial); /* chip UID, 24 lowercase hex digits */
        for (n = 0; n < 24; n++)
            string_buf[1 + n] = (uint8_t)serial[n];
        break;
    default:
        return NULL;
    }
    string_buf[0] = (uint16_t)(TUSB_DESC_STRING << 8 | (2u * n + 2u));
    return string_buf;
}

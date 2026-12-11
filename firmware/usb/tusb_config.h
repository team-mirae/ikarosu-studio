/* TinyUSB configuration for the diagnostic image: one CDC-ACM function (docs/spec/console.md "USB identity"). */
#ifndef IK_TUSB_CONFIG_H
#define IK_TUSB_CONFIG_H

#define CFG_TUSB_MCU OPT_MCU_STM32L4
#define CFG_TUSB_OS OPT_OS_NONE
#define CFG_TUSB_DEBUG 0
#define CFG_TUSB_RHPORT0_MODE (OPT_MODE_DEVICE | OPT_MODE_FULL_SPEED)

#define CFG_TUD_ENABLED 1
#define CFG_TUD_MAX_SPEED OPT_MODE_FULL_SPEED
#define CFG_TUD_ENDPOINT0_SIZE 64

#define CFG_TUD_CDC 1
#define CFG_TUD_MSC 0
#if IK_KEYBOARD
#define CFG_TUD_HID 4 /* keyboard; mouse buttons + consumer + system; bada-tide vendor; Vial raw HID */
#define CFG_TUD_HID_EP_BUFSIZE 64
#else
#define CFG_TUD_HID 0
#endif
#define CFG_TUD_MIDI 0
#define CFG_TUD_VENDOR 0

#define CFG_TUD_CDC_RX_BUFSIZE 128
#define CFG_TUD_CDC_TX_BUFSIZE 512
#define CFG_TUD_CDC_EP_BUFSIZE 64
/* The console must work with or without DTR, and must never lose queued output silently: no overwriting. */
#define CFG_TUD_CDC_TX_OVERWRITABLE_IF_NOT_CONNECTED 0

#endif

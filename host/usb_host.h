/* Finding the keyboard and talking to it (docs/spec/firmup.md "Device identities", "Entering the updater").
 * Implemented for macOS in usb_macos.c (IOKit). Enumeration only reads the OS's device registry: it sends nothing
 * to the keyboard. */
#ifndef IK_USB_HOST_H
#define IK_USB_HOST_H

#include <stdint.h>

#include "firmup.h"

typedef enum {
    IK_DEV_UPDATER,   /* 04fe:*, usage page 0xFF00 */
    IK_DEV_STOCK,     /* 04fe:*, usage page 0xFF60 */
    IK_DEV_OUR_DIAG,  /* 1209:494B, CDC console */
    IK_DEV_OUR_KBD,   /* 1209:494C: id = its 0xFF60 (Vial) interface, 0 if it has none yet */
} ik_dev_kind;

typedef struct {
    ik_dev_kind kind;
    uint16_t vid, pid;
    uint64_t id;          /* OS registry ID of the matched HID interface or serial port */
    uint64_t console_id;  /* our images: registry ID of the CDC console's serial port, 0 if none */
} ik_found;

const char *ik_dev_kind_name(ik_dev_kind k);

/* Waits about ms milliseconds, letting the OS deliver device notifications meanwhile (macOS run loop). */
void ik_usb_wait_ms(int ms);

/* Lists every matching interface; returns the count (at most max), or -1 on error. */
int ik_usb_scan(ik_found *out, int max);

/* Opens the HID interface with this registry ID for 64-byte report exchange (the updater). */
int ik_hid_open(uint64_t id, ik_hid_io *io);
void ik_hid_close(ik_hid_io *io);

/* Sends the 32-byte vendor report 0B 02 to an 0xFF60 interface; nothing else can be sent through it. */
int ik_hid_send_enter_updater(uint64_t id);

/* Sends AT+BOOT on the CDC console with this registry ID and waits up to 2 s for OK. */
int ik_serial_boot(uint64_t id);

#endif

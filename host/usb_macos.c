/* macOS implementation of usb_host.h: IOKit HID Manager for the HID interfaces, IORegistry and termios for the
 * CDC console. Never prints a serial number or a tty name (macOS derives /dev/cu.usbmodem* from the serial). */
#include "usb_host.h"

#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <IOKit/hid/IOHIDDevice.h>
#include <IOKit/hid/IOHIDManager.h>
#include <IOKit/serial/IOSerialKeys.h>
#include <IOKit/usb/USBSpec.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <termios.h>
#include <unistd.h>

#define VID_PFU 0x04FE
#define VID_OURS 0x1209
#define PID_DIAG 0x494B
#define PID_KBD 0x494C
#define UP_UPDATER 0xFF00
#define UP_VENDOR 0xFF60

const char *ik_dev_kind_name(ik_dev_kind k)
{
    switch (k) {
    case IK_DEV_UPDATER:
        return "PFU updater (usage page 0xFF00)";
    case IK_DEV_STOCK:
        return "stock application (usage page 0xFF60)";
    case IK_DEV_OUR_DIAG:
        return "ikarosu-studio diagnostic image (CDC console)";
    case IK_DEV_OUR_KBD:
        return "ikarosu-studio keyboard firmware";
    }
    return "?";
}

void ik_usb_wait_ms(int ms) { CFRunLoopRunInMode(kCFRunLoopDefaultMode, ms / 1000.0, false); }

static int num_prop(IOHIDDeviceRef d, CFStringRef key, long *out)
{
    CFTypeRef v = IOHIDDeviceGetProperty(d, key);
    if (!v || CFGetTypeID(v) != CFNumberGetTypeID())
        return -1;
    return CFNumberGetValue((CFNumberRef)v, kCFNumberLongType, out) ? 0 : -1;
}

/* True if any of the device's top-level usage pairs has this usage page. */
static int has_usage_page(IOHIDDeviceRef d, long page)
{
    long p;
    if (num_prop(d, CFSTR(kIOHIDPrimaryUsagePageKey), &p) == 0 && p == page)
        return 1;
    CFTypeRef pairs = IOHIDDeviceGetProperty(d, CFSTR(kIOHIDDeviceUsagePairsKey));
    if (!pairs || CFGetTypeID(pairs) != CFArrayGetTypeID())
        return 0;
    for (CFIndex i = 0; i < CFArrayGetCount((CFArrayRef)pairs); i++) {
        CFDictionaryRef pair = CFArrayGetValueAtIndex((CFArrayRef)pairs, i);
        CFNumberRef n = CFDictionaryGetValue(pair, CFSTR(kIOHIDDeviceUsagePageKey));
        long v;
        if (n && CFNumberGetValue(n, kCFNumberLongType, &v) && v == page)
            return 1;
    }
    return 0;
}

static uint64_t hid_id(IOHIDDeviceRef d)
{
    uint64_t id = 0;
    IORegistryEntryGetRegistryEntryID(IOHIDDeviceGetService(d), &id);
    return id;
}

typedef int (*hid_visit)(IOHIDDeviceRef d, void *ctx);

/* A fresh HID manager per pass: an unscheduled manager keeps the device set it saw when created, so devices that
 * appear later (the updater after 0B 02, the new image after Exit) would never be seen. */
static int each_hid(hid_visit fn, void *ctx)
{
    IOHIDManagerRef m = IOHIDManagerCreate(kCFAllocatorDefault, kIOHIDOptionsTypeNone);
    if (!m)
        return 0;
    IOHIDManagerSetDeviceMatching(m, NULL);
    CFSetRef set = IOHIDManagerCopyDevices(m);
    if (!set) {
        CFRelease(m);
        return 0;
    }
    CFIndex n = CFSetGetCount(set);
    const void **devs = calloc((size_t)n ? (size_t)n : 1, sizeof *devs);
    CFSetGetValues(set, devs);
    int r = 0;
    for (CFIndex i = 0; i < n && r == 0; i++)
        r = fn((IOHIDDeviceRef)devs[i], ctx);
    free(devs);
    CFRelease(set);
    CFRelease(m);
    return r;
}

typedef struct {
    ik_found *out;
    int max, n;
} scan_ctx;

/* PFU devices are classified per USB device, not per interface: the updater's 0xFF00 interface is its only one
 * (firmup.md), while some PFU applications expose 0xFF00 next to 0xFF60 (seen on a 04fe:0022 keyboard). */
#define MAX_PFU 16
typedef struct {
    long location, vid, pid;
    uint64_t id_ff00, id_ff60;
    int has_ff00, has_ff60, others;
} pfu_dev;

typedef struct {
    pfu_dev d[MAX_PFU];
    int n;
    scan_ctx *sc;
} pfu_ctx;

static int scan_hid(IOHIDDeviceRef d, void *vctx)
{
    pfu_ctx *c = vctx;
    long vid, pid, loc = 0;
    if (num_prop(d, CFSTR(kIOHIDVendorIDKey), &vid) || num_prop(d, CFSTR(kIOHIDProductIDKey), &pid))
        return 0;
    if (vid == VID_OURS && pid == PID_KBD) {
        /* one entry per keyboard, whichever of its HID interfaces is seen first; id = the Vial interface */
        ik_found *k = NULL;
        for (int i = 0; i < c->sc->n; i++)
            if (c->sc->out[i].kind == IK_DEV_OUR_KBD)
                k = &c->sc->out[i];
        if (!k && c->sc->n < c->sc->max) {
            k = &c->sc->out[c->sc->n++];
            *k = (ik_found){IK_DEV_OUR_KBD, (uint16_t)vid, (uint16_t)pid, 0, 0};
        }
        if (k && has_usage_page(d, UP_VENDOR))
            k->id = hid_id(d);
        return 0;
    }
    if (vid != VID_PFU)
        return 0;
    num_prop(d, CFSTR(kIOHIDLocationIDKey), &loc);
    pfu_dev *p = NULL;
    for (int i = 0; i < c->n; i++)
        if (c->d[i].location == loc && c->d[i].pid == pid)
            p = &c->d[i];
    if (!p) {
        if (c->n >= MAX_PFU)
            return 0;
        p = &c->d[c->n++];
        memset(p, 0, sizeof *p);
        p->location = loc, p->vid = vid, p->pid = pid;
    }
    if (has_usage_page(d, UP_UPDATER))
        p->has_ff00 = 1, p->id_ff00 = hid_id(d);
    else if (has_usage_page(d, UP_VENDOR))
        p->has_ff60 = 1, p->id_ff60 = hid_id(d);
    else
        p->others = 1;
    return 0;
}

static void classify_pfu(pfu_ctx *c)
{
    for (int i = 0; i < c->n; i++) {
        pfu_dev *p = &c->d[i];
        ik_found f = {IK_DEV_STOCK, (uint16_t)p->vid, (uint16_t)p->pid, 0, 0};
        if (p->has_ff60)
            f.id = p->id_ff60; /* an application; any 0xFF00 interface next to it is not the updater */
        else if (p->has_ff00 && !p->others)
            f.kind = IK_DEV_UPDATER, f.id = p->id_ff00;
        else
            continue;
        if (c->sc->n < c->sc->max)
            c->sc->out[c->sc->n++] = f;
    }
}

static int reg_num(io_registry_entry_t e, CFStringRef key, long *out)
{
    CFTypeRef v = IORegistryEntrySearchCFProperty(e, kIOServicePlane, key, kCFAllocatorDefault,
                                                  kIORegistryIterateRecursively | kIORegistryIterateParents);
    if (!v)
        return -1;
    int ok = CFGetTypeID(v) == CFNumberGetTypeID() && CFNumberGetValue((CFNumberRef)v, kCFNumberLongType, out);
    CFRelease(v);
    return ok ? 0 : -1;
}

typedef int (*serial_visit)(io_object_t svc, void *ctx);

static int each_diag_serial(serial_visit fn, void *ctx)
{
    io_iterator_t it;
    CFMutableDictionaryRef match = IOServiceMatching(kIOSerialBSDServiceValue);
    if (IOServiceGetMatchingServices(kIOMainPortDefault, match, &it) != KERN_SUCCESS)
        return -1;
    io_object_t svc;
    int r = 0;
    while (r == 0 && (svc = IOIteratorNext(it))) {
        long vid, pid;
        if (reg_num(svc, CFSTR(kUSBVendorID), &vid) == 0 && reg_num(svc, CFSTR(kUSBProductID), &pid) == 0 &&
            vid == VID_OURS && (pid == PID_DIAG || pid == PID_KBD))
            r = fn(svc, ctx);
        IOObjectRelease(svc);
    }
    IOObjectRelease(it);
    return r;
}

static int scan_serial(io_object_t svc, void *vctx)
{
    scan_ctx *c = vctx;
    uint64_t id = 0;
    long pid = 0;
    IORegistryEntryGetRegistryEntryID(svc, &id);
    reg_num(svc, CFSTR(kUSBProductID), &pid);
    if (pid == PID_KBD) { /* the keyboard firmware's console (DIP SW2 ON) belongs to its keyboard entry */
        for (int i = 0; i < c->n; i++)
            if (c->out[i].kind == IK_DEV_OUR_KBD) {
                c->out[i].console_id = id;
                return 0;
            }
        if (c->n < c->max)
            c->out[c->n++] = (ik_found){IK_DEV_OUR_KBD, VID_OURS, PID_KBD, 0, id};
        return 0;
    }
    if (c->n < c->max)
        c->out[c->n++] = (ik_found){IK_DEV_OUR_DIAG, VID_OURS, PID_DIAG, id, id};
    return 0;
}

int ik_usb_scan(ik_found *out, int max)
{
    scan_ctx c = {out, max, 0};
    pfu_ctx pc = {.n = 0, .sc = &c};
    each_hid(scan_hid, &pc);
    classify_pfu(&pc);
    if (each_diag_serial(scan_serial, &c) < 0)
        return -1;
    return c.n;
}

/* ----------------------------------------------------------------------------------------------- HID io */

#define QLEN 8

typedef struct {
    IOHIDDeviceRef dev;
    uint8_t inbuf[128];
    uint8_t q[QLEN][IK_REPORT_LEN];
    int qn;
} hid_t;

static void on_report(void *ctx, IOReturn result, void *sender, IOHIDReportType type, uint32_t rid, uint8_t *report,
                      CFIndex len)
{
    (void)sender, (void)type, (void)rid;
    hid_t *h = ctx;
    if (result != kIOReturnSuccess || h->qn >= QLEN)
        return;
    uint8_t *dst = h->q[h->qn++];
    memset(dst, 0, IK_REPORT_LEN);
    if (len == IK_REPORT_LEN + 1 && report[0] == 0) { /* a leading 00 surfaced by the OS is dropped */
        report++;
        len--;
    }
    memcpy(dst, report, len < IK_REPORT_LEN ? (size_t)len : IK_REPORT_LEN);
}

typedef struct {
    uint64_t id;
    IOHIDDeviceRef found;
} find_ctx;

static int find_hid(IOHIDDeviceRef d, void *vctx)
{
    find_ctx *f = vctx;
    if (hid_id(d) != f->id)
        return 0;
    CFRetain(d);
    f->found = d;
    return 1;
}

static IOHIDDeviceRef open_by_id(uint64_t id)
{
    find_ctx f = {id, NULL};
    each_hid(find_hid, &f);
    if (!f.found)
        return NULL;
    if (IOHIDDeviceOpen(f.found, kIOHIDOptionsTypeNone) != kIOReturnSuccess) {
        CFRelease(f.found);
        return NULL;
    }
    return f.found;
}

static int hid_write(void *ctx, const uint8_t r[IK_REPORT_LEN])
{
    hid_t *h = ctx;
    if (ik_firmup_request_allowed(r)) /* defence in depth: only Start/Send/End/Exit ever leave this tool */
        return -1;
    h->qn = 0; /* lockstep protocol: anything queued before this request is stale */
    return IOHIDDeviceSetReport(h->dev, kIOHIDReportTypeOutput, 0, r, IK_REPORT_LEN) == kIOReturnSuccess ? 0 : -1;
}

static int hid_read(void *ctx, uint8_t r[IK_REPORT_LEN], int timeout_ms)
{
    hid_t *h = ctx;
    CFAbsoluteTime until = CFAbsoluteTimeGetCurrent() + timeout_ms / 1000.0;
    while (h->qn == 0) {
        CFTimeInterval left = until - CFAbsoluteTimeGetCurrent();
        if (left <= 0)
            return 0;
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, left, true);
    }
    memcpy(r, h->q[0], IK_REPORT_LEN);
    memmove(h->q[0], h->q[1], (size_t)(h->qn - 1) * IK_REPORT_LEN);
    h->qn--;
    return 1;
}

int ik_hid_open(uint64_t id, ik_hid_io *io)
{
    hid_t *h = calloc(1, sizeof *h);
    if (!h)
        return -1;
    h->dev = open_by_id(id);
    if (!h->dev) {
        free(h);
        return -1;
    }
    IOHIDDeviceRegisterInputReportCallback(h->dev, h->inbuf, sizeof h->inbuf, on_report, h);
    IOHIDDeviceScheduleWithRunLoop(h->dev, CFRunLoopGetCurrent(), kCFRunLoopDefaultMode);
    io->ctx = h;
    io->write = hid_write;
    io->read = hid_read;
    return 0;
}

void ik_hid_close(ik_hid_io *io)
{
    hid_t *h = io->ctx;
    if (!h)
        return;
    IOHIDDeviceUnscheduleFromRunLoop(h->dev, CFRunLoopGetCurrent(), kCFRunLoopDefaultMode);
    IOHIDDeviceClose(h->dev, kIOHIDOptionsTypeNone);
    CFRelease(h->dev);
    free(h);
    io->ctx = NULL;
}

int ik_hid_send_enter_updater(uint64_t id)
{
    uint8_t r[IK_VENDOR_REPORT_LEN];
    ik_vendor_enter_updater(r);
    if (ik_vendor_report_allowed(r, sizeof r)) /* never 0B 01 */
        return -1;
    IOHIDDeviceRef d = open_by_id(id);
    if (!d)
        return -1;
    IOReturn rc = IOHIDDeviceSetReport(d, kIOHIDReportTypeOutput, 0, r, sizeof r);
    IOHIDDeviceClose(d, kIOHIDOptionsTypeNone);
    CFRelease(d);
    /* The application resets into the updater; the write may report an error as the device drops off the bus. */
    return rc == kIOReturnSuccess || rc == kIOReturnNotResponding || rc == kIOReturnAborted ? 0 : -1;
}

/* ------------------------------------------------------------------------------------------- CDC console */

typedef struct {
    uint64_t id;
    char path[256];
} tty_ctx;

static int find_tty(io_object_t svc, void *vctx)
{
    tty_ctx *t = vctx;
    uint64_t id = 0;
    IORegistryEntryGetRegistryEntryID(svc, &id);
    if (id != t->id)
        return 0;
    CFTypeRef p = IORegistryEntryCreateCFProperty(svc, CFSTR(kIOCalloutDeviceKey), kCFAllocatorDefault, 0);
    if (p && CFGetTypeID(p) == CFStringGetTypeID())
        CFStringGetCString((CFStringRef)p, t->path, sizeof t->path, kCFStringEncodingUTF8);
    if (p)
        CFRelease(p);
    return 1;
}

int ik_serial_boot(uint64_t id)
{
    tty_ctx t = {id, {0}};
    each_diag_serial(find_tty, &t);
    if (!t.path[0])
        return -1;
    int fd = open(t.path, O_RDWR | O_NOCTTY | O_NONBLOCK);
    if (fd < 0)
        return -1;
    struct termios tio;
    if (tcgetattr(fd, &tio) == 0) {
        cfmakeraw(&tio);
        cfsetspeed(&tio, B115200); /* meaningless on CDC-ACM, harmless */
        tio.c_cflag |= CLOCAL | CREAD;
        tcsetattr(fd, TCSANOW, &tio);
    }
    tcflush(fd, TCIOFLUSH);
    /* A leading CR ends any partial line the console may hold (an empty line is ignored). */
    static const char cmd[] = "\rAT+BOOT\r";
    int rc = -1;
    if (write(fd, cmd, sizeof cmd - 1) == (ssize_t)(sizeof cmd - 1)) {
        char line[128];
        size_t n = 0;
        CFAbsoluteTime until = CFAbsoluteTimeGetCurrent() + 2.0;
        while (rc != 0 && CFAbsoluteTimeGetCurrent() < until) {
            fd_set rs;
            FD_ZERO(&rs);
            FD_SET(fd, &rs);
            struct timeval tv = {0, 100000};
            if (select(fd + 1, &rs, NULL, NULL, &tv) <= 0)
                continue;
            char c;
            while (read(fd, &c, 1) == 1) {
                if (c == '\r' || c == '\n') {
                    line[n] = 0;
                    if (strcmp(line, "OK") == 0)
                        rc = 0;
                    n = 0;
                } else if (n + 1 < sizeof line) {
                    line[n++] = c;
                }
            }
        }
    }
    close(fd);
    return rc;
}

/* ikvial: headless Vial for our keyboard firmware (1209:494C, raw HID usage page 0xFF60, 32-byte reports;
 * docs/spec/vial.md). macOS (IOKit). Reads need nothing; writes need Vial unlocked (DIP SW1 ON, or the A S D F
 * chord) and act on the active profile.
 *
 *   ikvial status                     protocol, layer count, unlock status, active-profile note
 *   ikvial get LAYER ROW COL          keycode at that position (hex, Vial numbering)
 *   ikvial set LAYER ROW COL KEYCODE  write it, then read it back
 */
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/hid/IOHIDManager.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define VID 0x1209
#define PID 0x494C
#define REPORT 32

static uint8_t in_buf[REPORT];
static uint8_t last_reply[REPORT];
static int got_reply;

static void on_report(void *ctx, IOReturn r, void *sender, IOHIDReportType t, uint32_t id, uint8_t *rep,
                      CFIndex len)
{
    (void)ctx, (void)r, (void)sender, (void)t, (void)id;
    memset(last_reply, 0, REPORT);
    memcpy(last_reply, rep, len < REPORT ? (size_t)len : REPORT);
    got_reply = 1;
}

static long prop(IOHIDDeviceRef d, CFStringRef key)
{
    long v = -1;
    CFTypeRef p = IOHIDDeviceGetProperty(d, key);
    if (p && CFGetTypeID(p) == CFNumberGetTypeID())
        CFNumberGetValue((CFNumberRef)p, kCFNumberLongType, &v);
    return v;
}

static IOHIDDeviceRef open_vial(void)
{
    IOHIDManagerRef m = IOHIDManagerCreate(kCFAllocatorDefault, kIOHIDOptionsTypeNone);
    IOHIDManagerSetDeviceMatching(m, NULL);
    IOHIDManagerOpen(m, kIOHIDOptionsTypeNone);
    CFSetRef set = IOHIDManagerCopyDevices(m);
    if (!set)
        return NULL;
    CFIndex n = CFSetGetCount(set);
    const void **devs = calloc((size_t)n, sizeof *devs);
    CFSetGetValues(set, devs);
    IOHIDDeviceRef found = NULL;
    for (CFIndex i = 0; i < n; i++) {
        IOHIDDeviceRef d = (IOHIDDeviceRef)devs[i];
        if (prop(d, CFSTR(kIOHIDVendorIDKey)) == VID && prop(d, CFSTR(kIOHIDProductIDKey)) == PID &&
            prop(d, CFSTR(kIOHIDPrimaryUsagePageKey)) == 0xFF60 && prop(d, CFSTR(kIOHIDPrimaryUsageKey)) == 0x61)
            found = d;
    }
    if (!found || IOHIDDeviceOpen(found, kIOHIDOptionsTypeNone) != kIOReturnSuccess)
        return NULL;
    CFRetain(found);
    IOHIDDeviceRegisterInputReportCallback(found, in_buf, REPORT, on_report, NULL);
    IOHIDDeviceScheduleWithRunLoop(found, CFRunLoopGetCurrent(), kCFRunLoopDefaultMode);
    return found;
}

/* Sends a 32-byte request and waits up to 1 s for the reply. */
static int xfer(IOHIDDeviceRef d, const uint8_t *req, size_t n)
{
    uint8_t r[REPORT] = {0};
    memcpy(r, req, n);
    got_reply = 0;
    if (IOHIDDeviceSetReport(d, kIOHIDReportTypeOutput, 0, r, REPORT) != kIOReturnSuccess)
        return -1;
    for (int i = 0; i < 100 && !got_reply; i++)
        CFRunLoopRunInMode(kCFRunLoopDefaultMode, 0.01, false);
    return got_reply ? 0 : -1;
}

static int get_kc(IOHIDDeviceRef d, int l, int r, int c, unsigned *kc)
{
    const uint8_t q[] = {0x04, (uint8_t)l, (uint8_t)r, (uint8_t)c};
    if (xfer(d, q, sizeof q) || last_reply[0] != 0x04)
        return -1;
    *kc = (unsigned)last_reply[4] << 8 | last_reply[5];
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 2) {
        fprintf(stderr, "usage: ikvial status | get L R C | set L R C KEYCODE\n");
        return 2;
    }
    IOHIDDeviceRef d = open_vial();
    if (!d) {
        fprintf(stderr, "ikvial: no 1209:494C Vial interface found\n");
        return 1;
    }
    if (!strcmp(argv[1], "status")) {
        const uint8_t proto[] = {0x01};
        if (xfer(d, proto, 1) == 0)
            printf("via protocol %u\n", last_reply[1] << 8 | last_reply[2]);
        const uint8_t layers[] = {0x11};
        if (xfer(d, layers, 1) == 0)
            printf("layers %u\n", last_reply[1]);
        const uint8_t unlock[] = {0xFE, 0x05};
        if (xfer(d, unlock, 2) == 0)
            printf("unlocked %u (in progress %u)\n", last_reply[0], last_reply[1]);
        return 0;
    }
    if (!strcmp(argv[1], "get") && argc == 5) {
        unsigned kc;
        if (get_kc(d, atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), &kc)) {
            fprintf(stderr, "ikvial: no reply\n");
            return 1;
        }
        printf("%04x\n", kc);
        return 0;
    }
    if (!strcmp(argv[1], "set") && argc == 6) {
        int l = atoi(argv[2]), r = atoi(argv[3]), c = atoi(argv[4]);
        unsigned kc = (unsigned)strtoul(argv[5], NULL, 16), old, now;
        if (get_kc(d, l, r, c, &old)) {
            fprintf(stderr, "ikvial: no reply\n");
            return 1;
        }
        const uint8_t q[] = {0x05, (uint8_t)l, (uint8_t)r, (uint8_t)c, (uint8_t)(kc >> 8), (uint8_t)kc};
        if (xfer(d, q, sizeof q) || get_kc(d, l, r, c, &now)) {
            fprintf(stderr, "ikvial: no reply\n");
            return 1;
        }
        printf("L%d (%d,%d): %04x -> %04x%s\n", l, r, c, old, now, now == kc ? "" : "  (REFUSED: locked?)");
        return now == kc ? 0 : 1;
    }
    fprintf(stderr, "usage: ikvial status | get L R C | set L R C KEYCODE\n");
    return 2;
}

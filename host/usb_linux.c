/* Linux implementation of usb_host.h: hidraw for the HID interfaces, ttyACM for the CDC console, sysfs to find
 * them (docs/spec/firmup.md "Device identities"). Enumeration reads sysfs and report descriptors only: it sends
 * nothing to a keyboard. Needs read/write access to /dev/hidraw* and /dev/ttyACM* (root, or a udev rule). */
#define _GNU_SOURCE
#include "usb_host.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <linux/hidraw.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <time.h>
#include <unistd.h>

#define VID_PFU 0x04FE
#define VID_OURS 0x1209
#define PID_DIAG 0x494B
#define PID_KBD 0x494C
#define UP_UPDATER 0xFF00
#define UP_VENDOR 0xFF60
#define MAX_NODES 64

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

void ik_usb_wait_ms(int ms)
{
    struct timespec ts = {ms / 1000, (long)(ms % 1000) * 1000000L};
    nanosleep(&ts, NULL);
}

/* Registry of the nodes found by the last scan; an id is index + 1 and stays valid until the next scan. */
static char nodes[MAX_NODES][300];
static int nnodes;

static uint64_t remember(const char *dev)
{
    for (int i = 0; i < nnodes; i++)
        if (!strcmp(nodes[i], dev))
            return (uint64_t)i + 1;
    if (nnodes == MAX_NODES)
        return 0;
    snprintf(nodes[nnodes], sizeof nodes[0], "%s", dev);
    return (uint64_t)++nnodes;
}

static const char *node(uint64_t id) { return id && id <= (uint64_t)nnodes ? nodes[id - 1] : NULL; }

static int read_hex(const char *path)
{
    FILE *f = fopen(path, "r");
    int v = -1;
    if (f) {
        if (fscanf(f, "%x", (unsigned *)&v) != 1)
            v = -1;
        fclose(f);
    }
    return v;
}

/* The USB device directory above a sysfs node (the first ancestor with idVendor). */
static int usb_device_of(const char *sysnode, char out[PATH_MAX])
{
    char p[PATH_MAX];
    if (!realpath(sysnode, p))
        return -1;
    for (;;) {
        char probe[PATH_MAX + 16];
        snprintf(probe, sizeof probe, "%s/idVendor", p);
        if (access(probe, R_OK) == 0) {
            snprintf(out, PATH_MAX, "%s", p);
            return 0;
        }
        char *slash = strrchr(p, '/');
        if (!slash || slash == p)
            return -1;
        *slash = 0;
    }
}

/* First Usage Page item of a report descriptor (05 xx or 06 xx xx). */
static int usage_page_of(int fd)
{
    int size = 0;
    struct hidraw_report_descriptor d;
    if (ioctl(fd, HIDIOCGRDESCSIZE, &size) < 0 || size <= 0)
        return -1;
    d.size = (unsigned)size;
    if (ioctl(fd, HIDIOCGRDESC, &d) < 0)
        return -1;
    for (unsigned i = 0; i + 1 < d.size;) {
        uint8_t b = d.value[i];
        unsigned len = b & 3u;
        if (len == 3)
            len = 4;
        if ((b & 0xFC) == 0x04) /* Usage Page, global */
            return len == 1 ? d.value[i + 1] : len == 2 ? (d.value[i + 1] | d.value[i + 2] << 8) : -1;
        i += 1 + len;
    }
    return -1;
}

typedef struct {
    char usbdev[PATH_MAX];
    int vid, pid;
    uint64_t ff00, ff60;
    int others;
} devrec;

int ik_usb_scan(ik_found *out, int max)
{
    devrec devs[16];
    int ndev = 0, n = 0;
    nnodes = 0;

    DIR *d = opendir("/sys/class/hidraw");
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (strncmp(e->d_name, "hidraw", 6))
                continue;
            char sys[PATH_MAX], usb[PATH_MAX], devpath[300];
            snprintf(sys, sizeof sys, "/sys/class/hidraw/%s/device", e->d_name);
            if (usb_device_of(sys, usb))
                continue;
            char p[PATH_MAX + 16];
            snprintf(p, sizeof p, "%s/idVendor", usb);
            int vid = read_hex(p);
            snprintf(p, sizeof p, "%s/idProduct", usb);
            int pid = read_hex(p);
            if (vid != VID_PFU && !(vid == VID_OURS && pid == PID_KBD))
                continue;
            snprintf(devpath, sizeof devpath, "/dev/%s", e->d_name);
            int fd = open(devpath, O_RDONLY | O_CLOEXEC);
            if (fd < 0)
                continue;
            int page = usage_page_of(fd);
            close(fd);
            devrec *r = NULL;
            for (int i = 0; i < ndev; i++)
                if (!strcmp(devs[i].usbdev, usb))
                    r = &devs[i];
            if (!r) {
                if (ndev == 16)
                    continue;
                r = &devs[ndev++];
                memset(r, 0, sizeof *r);
                snprintf(r->usbdev, sizeof r->usbdev, "%s", usb);
                r->vid = vid, r->pid = pid;
            }
            if (page == UP_UPDATER)
                r->ff00 = remember(devpath);
            else if (page == UP_VENDOR)
                r->ff60 = remember(devpath);
            else
                r->others = 1;
        }
        closedir(d);
    }
    for (int i = 0; i < ndev && n < max; i++) {
        devrec *r = &devs[i];
        if (r->vid == VID_OURS) {
            out[n++] = (ik_found){IK_DEV_OUR_KBD, (uint16_t)r->vid, (uint16_t)r->pid, r->ff60, 0};
        } else if (r->ff60) { /* an application; a 0xFF00 interface beside it is not the updater */
            out[n++] = (ik_found){IK_DEV_STOCK, (uint16_t)r->vid, (uint16_t)r->pid, r->ff60, 0};
        } else if (r->ff00 && !r->others) {
            out[n++] = (ik_found){IK_DEV_UPDATER, (uint16_t)r->vid, (uint16_t)r->pid, r->ff00, 0};
        }
    }

    /* CDC consoles of our images */
    d = opendir("/sys/class/tty");
    if (d) {
        struct dirent *e;
        while ((e = readdir(d))) {
            if (strncmp(e->d_name, "ttyACM", 6))
                continue;
            char sys[PATH_MAX], usb[PATH_MAX], devpath[300];
            snprintf(sys, sizeof sys, "/sys/class/tty/%s/device", e->d_name);
            if (usb_device_of(sys, usb))
                continue;
            char p[PATH_MAX + 16];
            snprintf(p, sizeof p, "%s/idVendor", usb);
            int vid = read_hex(p);
            snprintf(p, sizeof p, "%s/idProduct", usb);
            int pid = read_hex(p);
            if (vid != VID_OURS || (pid != PID_DIAG && pid != PID_KBD))
                continue;
            snprintf(devpath, sizeof devpath, "/dev/%s", e->d_name);
            uint64_t id = remember(devpath);
            if (pid == PID_KBD) {
                int k = -1;
                for (int i = 0; i < n; i++)
                    if (out[i].kind == IK_DEV_OUR_KBD)
                        k = i;
                if (k >= 0)
                    out[k].console_id = id;
                else if (n < max)
                    out[n++] = (ik_found){IK_DEV_OUR_KBD, VID_OURS, PID_KBD, 0, id};
            } else if (n < max) {
                out[n++] = (ik_found){IK_DEV_OUR_DIAG, VID_OURS, PID_DIAG, id, id};
            }
        }
        closedir(d);
    }
    return n;
}

/* ----------------------------------------------------------------------------------------------- HID io */

typedef struct {
    int fd;
} hid_t;

static int hid_write(void *ctx, const uint8_t r[IK_REPORT_LEN])
{
    hid_t *h = ctx;
    uint8_t buf[IK_REPORT_LEN + 1];
    if (ik_firmup_request_allowed(r)) /* defence in depth: only Start/Send/End/Exit ever leave this tool */
        return -1;
    /* drop anything stale: the protocol is lockstep */
    uint8_t junk[IK_REPORT_LEN + 1];
    while (read(h->fd, junk, sizeof junk) > 0) {
    }
    buf[0] = 0x00; /* no report IDs: hidraw wants a leading zero */
    memcpy(buf + 1, r, IK_REPORT_LEN);
    return write(h->fd, buf, sizeof buf) == (ssize_t)sizeof buf ? 0 : -1;
}

static int hid_read(void *ctx, uint8_t r[IK_REPORT_LEN], int timeout_ms)
{
    hid_t *h = ctx;
    struct pollfd p = {h->fd, POLLIN, 0};
    int rc = poll(&p, 1, timeout_ms);
    if (rc < 0)
        return -1;
    if (rc == 0)
        return 0;
    uint8_t buf[IK_REPORT_LEN + 1];
    ssize_t n = read(h->fd, buf, sizeof buf);
    if (n <= 0)
        return -1;
    memset(r, 0, IK_REPORT_LEN);
    if (n == IK_REPORT_LEN + 1 && buf[0] == 0) /* a leading 00 surfaced by the OS is dropped */
        memcpy(r, buf + 1, IK_REPORT_LEN);
    else
        memcpy(r, buf, (size_t)n < IK_REPORT_LEN ? (size_t)n : IK_REPORT_LEN);
    return 1;
}

int ik_hid_open(uint64_t id, ik_hid_io *io)
{
    const char *dev = node(id);
    if (!dev)
        return -1;
    hid_t *h = calloc(1, sizeof *h);
    if (!h)
        return -1;
    h->fd = open(dev, O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (h->fd < 0) {
        fprintf(stderr, "ikflash: %s: %s\n", dev, strerror(errno));
        free(h);
        return -1;
    }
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
    close(h->fd);
    free(h);
    io->ctx = NULL;
}

int ik_hid_send_enter_updater(uint64_t id)
{
    uint8_t r[IK_VENDOR_REPORT_LEN], buf[IK_VENDOR_REPORT_LEN + 1];
    ik_vendor_enter_updater(r);
    if (ik_vendor_report_allowed(r, sizeof r)) /* never 0B 01 */
        return -1;
    const char *dev = node(id);
    int fd = dev ? open(dev, O_RDWR | O_CLOEXEC) : -1;
    if (fd < 0)
        return -1;
    buf[0] = 0x00;
    memcpy(buf + 1, r, sizeof r);
    ssize_t n = write(fd, buf, sizeof buf);
    close(fd);
    /* the application resets into the updater; the write may fail as the device drops off the bus */
    return n == (ssize_t)sizeof buf || errno == ENODEV || errno == EPIPE || errno == EIO ? 0 : -1;
}

/* ------------------------------------------------------------------------------------------- CDC console */

int ik_serial_boot(uint64_t id)
{
    const char *dev = node(id);
    if (!dev)
        return -1;
    int fd = open(dev, O_RDWR | O_NOCTTY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0) {
        fprintf(stderr, "ikflash: console: %s\n", strerror(errno));
        return -1;
    }
    struct termios tio;
    if (tcgetattr(fd, &tio) == 0) {
        cfmakeraw(&tio);
        cfsetspeed(&tio, B115200); /* meaningless on CDC-ACM, harmless */
        tio.c_cflag |= CLOCAL | CREAD;
        tcsetattr(fd, TCSANOW, &tio);
    }
    tcflush(fd, TCIOFLUSH);
    static const char cmd[] = "\rAT+BOOT\r"; /* a leading CR ends any partial line (an empty line is ignored) */
    int rc = -1;
    if (write(fd, cmd, sizeof cmd - 1) == (ssize_t)(sizeof cmd - 1)) {
        char line[128];
        size_t n = 0;
        for (int waited = 0; rc != 0 && waited < 2000; waited += 100) {
            struct pollfd p = {fd, POLLIN, 0};
            if (poll(&p, 1, 100) <= 0)
                continue;
            char c;
            while (read(fd, &c, 1) == 1) {
                if (c == '\r' || c == '\n') {
                    line[n] = 0;
                    if (!strcmp(line, "OK"))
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

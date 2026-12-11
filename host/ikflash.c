/*
 * ikflash: install an application image through PFU's updater (docs/spec/firmup.md). macOS and Linux.
 *
 * Dry run by default: checks the file, prints the plan and the keyboards it can see, sends nothing.
 * Only --execute sends anything to a keyboard.
 */
#include "container.h"
#include "firmup.h"
#include "image.h"
#include "usb_host.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define WAIT_UPDATER_S 15
#define WAIT_NEW_IMAGE_S 15
#define WAIT_MANUAL_S 60
#define MAX_FOUND 16

static void usage(void)
{
    fprintf(stderr,
            "usage: ikflash [--execute] [--pfu-pid <hex>] <image>\n"
            "       ikflash [--execute] [--pfu-pid <hex>] --container [--allow-model <model>] <PFU container>\n"
            "Without --execute nothing is sent to the keyboard.\n"
            "--pfu-pid: consider only PFU (04fe) devices with this product ID, e.g. 0015 for the Studio JIS,\n"
            "           when another PFU keyboard must stay plugged in.\n");
    exit(2);
}

static void hexreq(const char *label, const uint8_t *r, size_t n)
{
    ik_hex_line(label, r, n);
}

static void print_plan(const char *file, const uint8_t *img, size_t len)
{
    ik_image_stats st;
    uint8_t r[IK_REPORT_LEN];
    ik_image_stats_of(img, len, &st);
    printf("file          %s\n", file);
    printf("size          %zu bytes\n", st.len);
    printf("packets       %zu (last %zu bytes)\n", st.packets, st.last_packet);
    printf("sum8          0x%02x\n", st.sum8);
    hexreq("Start        ", r, ik_req_start(r, (uint32_t)len));
    hexreq("first Send   ", r, ik_req_send(r, 0, img, len < IK_PACKET_DATA ? len : IK_PACKET_DATA));
    size_t last_off = (st.packets - 1) * IK_PACKET_DATA;
    hexreq("last Send    ", r, ik_req_send(r, (uint32_t)last_off, img + last_off, st.last_packet));
    hexreq("End          ", r, ik_req_end(r, st.sum8));
    hexreq("Exit         ", r, ik_req_exit(r));
}

static long pfu_pid = -1; /* --pfu-pid: -1 = every PFU product ID */

/* Every scan goes through the --pfu-pid filter, so the refusal of a second keyboard and the waits for the updater
 * and for the new image all see the same narrowed set (DECISIONS.md, D-FLASH-SELECT). */
static int scan(ik_found *f)
{
    int n = ik_usb_scan(f, MAX_FOUND);
    if (n < 0) {
        fprintf(stderr, "ikflash: cannot enumerate USB devices\n");
        return n;
    }
    int k = 0;
    for (int i = 0; i < n; i++)
        if (pfu_pid < 0 || f[i].vid != 0x04FE || f[i].pid == pfu_pid)
            f[k++] = f[i];
    return k;
}

/* Waits for exactly one updater interface; returns its index in f or -1. */
static int wait_for_updater(ik_found *f, int seconds)
{
    for (int i = 0; i < seconds * 4; i++) {
        int n = scan(f), at = -1, count = 0;
        for (int k = 0; k < n; k++)
            if (f[k].kind == IK_DEV_UPDATER)
                at = k, count++;
        if (count > 1) {
            fprintf(stderr, "ikflash: more than one updater interface; unplug the other keyboards\n");
            return -1;
        }
        if (count == 1)
            return at;
        ik_usb_wait_ms(250);
    }
    return -1;
}

static void progress(void *ctx, size_t done, size_t total)
{
    (void)ctx;
    if (done == total || done % (IK_PACKET_DATA * 64) == 0) {
        printf("\r  sent %zu / %zu bytes", done, total);
        fflush(stdout);
    }
}

int main(int argc, char **argv)
{
    int execute = 0, container = 0;
    const char *file = NULL, *allow_model = NULL;
    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--execute") == 0)
            execute = 1;
        else if (strcmp(argv[i], "--container") == 0)
            container = 1;
        else if (strcmp(argv[i], "--allow-model") == 0 && i + 1 < argc)
            allow_model = argv[++i];
        else if (strcmp(argv[i], "--pfu-pid") == 0 && i + 1 < argc) {
            char *end;
            pfu_pid = strtol(argv[++i], &end, 16);
            if (*end || pfu_pid < 0 || pfu_pid > 0xFFFF)
                usage();
        }
        else if (argv[i][0] == '-' || file)
            usage();
        else
            file = argv[i];
    }
    if (!file)
        usage();

    char err[256];
    size_t flen;
    uint8_t *buf = ik_read_file(file, &flen);
    if (!buf)
        return 1;
    const uint8_t *img = buf;
    size_t len = flen;
    if (container) {
        ik_container c;
        if (ik_container_parse(buf, flen, &c, err, sizeof err)) {
            fprintf(stderr, "ikflash: %s: %s\n", file, err);
            return 1;
        }
        if (strcmp(c.model, IK_EXPECTED_MODEL) != 0 && !(allow_model && strcmp(allow_model, c.model) == 0)) {
            fprintf(stderr, "ikflash: container is for model %s, not %s (override: --allow-model %s)\n", c.model,
                    IK_EXPECTED_MODEL, c.model);
            return 1;
        }
        printf("container     model %s, firmware %s; installing MAIN only\n", c.model, c.fwversion);
        img = buf + c.rec[0].offset;
        len = c.rec[0].len;
    }
    if (ik_image_check(img, len, err, sizeof err)) {
        fprintf(stderr, "ikflash: %s: %s\n", file, err);
        return 1;
    }
    print_plan(file, img, len);

    ik_found f[MAX_FOUND];
    int n = scan(f);
    if (n < 0)
        return 1;
    if (pfu_pid >= 0)
        printf("selection     PFU devices with product ID %04lx only\n", pfu_pid);
    printf("keyboards     %d found\n", n);
    for (int i = 0; i < n; i++)
        printf("  %04x:%04x  %s\n", f[i].vid, f[i].pid, ik_dev_kind_name(f[i].kind));

    if (!execute) {
        printf("dry run: nothing sent. Add --execute to install.\n");
        return 0;
    }
    if (n == 0) {
        fprintf(stderr, "ikflash: keyboard not found\n");
        return 1;
    }
    if (n > 1) {
        fprintf(stderr, "ikflash: more than one keyboard interface matches; unplug all but one keyboard\n");
        return 1;
    }

    /* Entering the updater (firmup.md table). */
    switch (f[0].kind) {
    case IK_DEV_UPDATER:
        printf("updater already up\n");
        break;
    case IK_DEV_STOCK:
        printf("stock application: sending 0B 02\n");
        if (ik_hid_send_enter_updater(f[0].id)) {
            fprintf(stderr, "ikflash: could not send 0B 02\n");
            return 1;
        }
        break;
    case IK_DEV_OUR_KBD:
        if (f[0].console_id) { /* DIP SW2 ON: the diagnostic console, no chord needed */
            printf("ikarosu-studio keyboard firmware: sending AT+BOOT on its console\n");
            if (ik_serial_boot(f[0].console_id)) {
                fprintf(stderr, "ikflash: no OK to AT+BOOT\n");
                return 1;
            }
        } else if (f[0].id) { /* Vial's bootloader jump (0B), behind the presence chord (firmup.md) */
            printf("ikarosu-studio keyboard firmware: hold A S D F (Vial unlock; not needed with DIP SW1 ON) and "
                   "press Return here... ");
            fflush(stdout);
            (void)getchar();
            if (ik_hid_send_enter_updater(f[0].id)) {
                fprintf(stderr, "ikflash: could not send 0B 02\n");
                return 1;
            }
        } else {
            printf("ikarosu-studio keyboard firmware without Vial or console: unplug the keyboard, hold Esc and plug\n"
                   "it in again (or set DIP SW6 ON and replug). Waiting %d s for the updater.\n", WAIT_MANUAL_S);
            int at2 = wait_for_updater(f, WAIT_MANUAL_S);
            if (at2 < 0) {
                fprintf(stderr, "ikflash: the updater did not appear\n");
                return 1;
            }
        }
        break;
    case IK_DEV_OUR_DIAG:
        printf("diagnostic image: sending AT+BOOT\n");
        if (ik_serial_boot(f[0].id)) {
            fprintf(stderr, "ikflash: no OK to AT+BOOT\n");
            return 1;
        }
        break;
    }
    int at = wait_for_updater(f, WAIT_UPDATER_S);
    if (at < 0) {
        fprintf(stderr, "ikflash: the updater did not appear within %d s\n", WAIT_UPDATER_S);
        return 1;
    }

    ik_hid_io io;
    if (ik_hid_open(f[at].id, &io)) {
        fprintf(stderr, "ikflash: cannot open the updater interface\n");
        return 1;
    }
    printf("installing %zu bytes\n", len);
    int rc = ik_firmup_install(&io, img, len, progress, NULL, err, sizeof err);
    printf("\n");
    ik_hid_close(&io);
    if (rc) {
        fprintf(stderr, "ikflash: install aborted: %s\n"
                        "The keyboard stays in the updater; run the install again from the start.\n",
                err);
        return 1;
    }
    printf("installed; waiting for the new image\n");

    for (int i = 0; i < WAIT_NEW_IMAGE_S * 4; i++) {
        ik_usb_wait_ms(250);
        n = scan(f);
        for (int k = 0; k < n; k++) {
            if (f[k].kind != IK_DEV_UPDATER) {
                printf("came back as %04x:%04x, %s\n", f[k].vid, f[k].pid, ik_dev_kind_name(f[k].kind));
                return 0;
            }
        }
    }
    printf("nothing new appeared within %d s. Unplug the keyboard for 5 s (batteries out) and plug it in again.\n",
           WAIT_NEW_IMAGE_S);
    return 1;
}

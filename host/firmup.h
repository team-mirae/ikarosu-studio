/* PFU updater protocol (F7 requests, F6 replies): docs/spec/firmup.md. Transport-independent. */
#ifndef IK_FIRMUP_H
#define IK_FIRMUP_H

#include <stddef.h>
#include <stdint.h>

#define IK_REPORT_LEN 64u
#define IK_VENDOR_REPORT_LEN 32u
#define IK_REPLY_TIMEOUT_MS 3000

/* A 64-byte HID report transport to the updater interface (usage page 0xFF00). */
typedef struct {
    void *ctx;
    /* Sends one 64-byte output report. 0 = ok. */
    int (*write)(void *ctx, const uint8_t report[IK_REPORT_LEN]);
    /* Waits up to timeout_ms for one input report. 1 = got one, 0 = timeout, -1 = error. */
    int (*read)(void *ctx, uint8_t report[IK_REPORT_LEN], int timeout_ms);
} ik_hid_io;

/* Request builders; each fills a whole zero-padded 64-byte report and returns the request length. */
size_t ik_req_start(uint8_t r[IK_REPORT_LEN], uint32_t size);
size_t ik_req_send(uint8_t r[IK_REPORT_LEN], uint32_t offset, const uint8_t *data, size_t n);
size_t ik_req_end(uint8_t r[IK_REPORT_LEN], uint8_t sum8);
size_t ik_req_exit(uint8_t r[IK_REPORT_LEN]);

/* Expected reply prefixes; return the prefix length. */
size_t ik_rep_start(uint8_t p[16], uint32_t size);
size_t ik_rep_send(uint8_t p[16], uint32_t offset, size_t n, uint8_t sum8);
size_t ik_rep_end(uint8_t p[16], uint8_t sum8);

/* Last line of defence: 0 only for the four requests this tool may ever send (Start at 0x08008400,
 * Send, End, Exit; type 00). Every transport write goes through it. */
int ik_firmup_request_allowed(const uint8_t r[IK_REPORT_LEN]);

/* The stock application's "reboot into PFU's updater" report: 0B 02 + 30 zero bytes. */
void ik_vendor_enter_updater(uint8_t r[IK_VENDOR_REPORT_LEN]);
/* 0 only for exactly that report (never 0B 01, which leads to ST's ROM DFU). */
int ik_vendor_report_allowed(const uint8_t *r, size_t len);

typedef void (*ik_progress_fn)(void *ctx, size_t done, size_t total);

/* Start, Send x N, End, Exit. Aborts at the first missing or wrong reply. 0 = ok. */
int ik_firmup_install(const ik_hid_io *io, const uint8_t *img, size_t len, ik_progress_fn progress, void *pctx,
                      char *err, size_t errlen);

#endif

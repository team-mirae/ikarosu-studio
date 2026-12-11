/* Host driver for the tide core, for tide_harness.py. One command per line on stdin:
 *   TIME <ms>  RANDOM <hex>  PRESENCE <0|1>  REFUSE <0|1>  REQ <hex>  KEY <usage> <down> <mods>
 *   EVENT  TAKES <usage>  ACTIVE
 * Replies one line each: hex report, NONE, or a value. */
#include "../firmware/tide/tide.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t now;
static uint8_t rnd[256];
static unsigned rnd_n, rnd_pos;
static int presence, refused;

uint64_t tide_port_now_ms(void) { return now; }
int tide_port_random(uint8_t *out, unsigned n)
{
    if (rnd_pos + n > rnd_n)
        return -1;
    memcpy(out, rnd + rnd_pos, n);
    rnd_pos += n;
    return 0;
}
bool tide_port_presence(uint8_t request) { (void)request; return presence; }
bool tide_port_refused(void) { return refused; }

static size_t hexin(const char *s, uint8_t *out, size_t max)
{
    size_t n = 0;
    while (s[0] && s[1] && n < max) {
        unsigned v;
        if (sscanf(s, "%2x", &v) != 1)
            break;
        out[n++] = (uint8_t)v;
        s += 2;
    }
    return n;
}

static void hexout(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++)
        printf("%02x", p[i]);
    printf("\n");
}

int main(void)
{
    char line[1024];
    tide_init();
    while (fgets(line, sizeof line, stdin)) {
        char cmd[16];
        if (sscanf(line, "%15s", cmd) != 1)
            continue;
        const char *arg = line + strlen(cmd);
        while (*arg == ' ')
            arg++;
        if (!strcmp(cmd, "TIME")) {
            now = strtoull(arg, 0, 10);
            printf("ok\n");
        } else if (!strcmp(cmd, "RANDOM")) {
            rnd_n = (unsigned)hexin(arg, rnd, sizeof rnd);
            rnd_pos = 0;
            printf("ok\n");
        } else if (!strcmp(cmd, "PRESENCE")) {
            presence = atoi(arg);
            printf("ok\n");
        } else if (!strcmp(cmd, "REFUSE")) {
            refused = atoi(arg);
            printf("ok\n");
        } else if (!strcmp(cmd, "REQ")) {
            uint8_t q[64] = {0}, r[64];
            hexin(arg, q, 64);
            if (tide_request(q, r))
                hexout(r, 64);
            else
                printf("NONE\n");
        } else if (!strcmp(cmd, "KEY")) {
            unsigned u, d, m;
            sscanf(arg, "%x %u %x", &u, &d, &m);
            tide_key_event((uint8_t)u, d != 0, (uint8_t)m);
            printf("ok\n");
        } else if (!strcmp(cmd, "EVENT")) {
            uint8_t r[64];
            if (tide_next_event(r))
                hexout(r, 64);
            else
                printf("NONE\n");
        } else if (!strcmp(cmd, "TAKES")) {
            unsigned u;
            sscanf(arg, "%x", &u);
            printf("%d\n", tide_takes((uint8_t)u));
        } else if (!strcmp(cmd, "ACTIVE")) {
            printf("%d\n", tide_session_active());
        }
        fflush(stdout);
    }
    return 0;
}

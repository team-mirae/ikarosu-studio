/*
 * bada-tide v2.1, keyboard side: docs/spec/tide.md (which adopts team-mirae/ikarosu docs/tide.md for the protocol).
 * Portable: time, randomness, the presence chord and the refusal come from the tide_port_* functions below.
 * Pairing keys live in RAM only in this build (user decision 2026-12-11): lost at power-off.
 */
#ifndef IK_TIDE_H
#define IK_TIDE_H

#include <stdbool.h>
#include <stdint.h>

#define TIDE_REPORT 64u
#define TIDE_MAJOR 2u
#define TIDE_MINOR 1u
#define TIDE_FEATURES 0x71u /* key events, take, paired sessions with encryption, unpair one */
#define TIDE_LEASE_MS 3000u
#define TIDE_BACKSTOP_MS 10000u
#define TIDE_SLOTS 4u
#define TIDE_EVENTS 6u

enum { TIDE_OK = 0, TIDE_UNSUPPORTED = 1, TIDE_NO_SESSION = 2, TIDE_BAD_VALUE = 3, TIDE_BLOCKED = 4,
       TIDE_PRESENCE = 5, TIDE_AUTH_FAILED = 6 };

/* Provided by the system (firmware glue or host test). */
uint64_t tide_port_now_ms(void);
int tide_port_random(uint8_t *out, unsigned n); /* 0 = ok */
bool tide_port_presence(uint8_t request);        /* true = granted now; false = pending (status 5) */
bool tide_port_refused(void);                    /* true while tide must refuse (ANSI compatibility mode) */

void tide_init(void);

/* One 64-byte output report from the vendor interface. Returns true and fills reply when a reply is due. */
bool tide_request(const uint8_t req[TIDE_REPORT], uint8_t reply[TIDE_REPORT]);

/* One of the seven language usages went down or up in the report sent to the host (before take). */
void tide_key_event(uint8_t usage, bool down, uint8_t mods);

/* Unsolicited key-event report, if one is queued. Call once per USB pass, only while no reply waits. */
bool tide_next_event(uint8_t out[TIDE_REPORT]);

/* True if this usage must be left out of the keyboard reports now (take, while a lease holds). */
bool tide_takes(uint8_t usage);

/* Lease expiry and the refusal re-check; call every pass. */
void tide_poll(void);

bool tide_session_active(void);

#endif

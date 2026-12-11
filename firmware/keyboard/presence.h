/*
 * The presence chord (vial.md "Presence chord", after team-mirae/ikarosu docs/presence.md): A S D F held 2 s with
 * every other key released. Gated requests are refused and recorded as pending (15 s); completing the chord grants
 * the pending request for 10 s; a second, different request refuses both for 15 s. DIP SW1 ON grants at once.
 * Portable: time and switch states come in as arguments.
 */
#ifndef IK_PRESENCE_H
#define IK_PRESENCE_H

#include <stdbool.h>
#include <stdint.h>

#define PRESENCE_HOLD_MS 2000u
#define PRESENCE_PENDING_MS 15000u
#define PRESENCE_GRANT_MS 10000u
#define PRESENCE_CONFLICT_MS 15000u

enum { PR_NONE = 0, PR_TIDE_PAIR = 1, PR_TIDE_UNPAIR_ALL = 2, PR_VIAL = 3, PR_VIAL_CRITICAL = 4, PR_EEWRITE = 5 };

typedef struct {
    uint64_t chord_since; /* 0 = chord not held */
    uint8_t pending, granted;
    uint64_t pending_until, granted_until, conflict_until;
    /* Vial: the chord unlocks at once (no resend), so the module reports it */
    bool vial_unlocked_now, vial_critical_now;
} ik_presence;

void ik_presence_init(ik_presence *p);

/* Called with every matrix pass: chord = exactly A S D F held. Grants a pending request after 2 s. */
void ik_presence_update(ik_presence *p, uint64_t now, bool chord);

/* A gated request. True = allowed now (SW1 ON, or a grant for this kind, consumed once). False = refused; the
 * request is now pending (or a conflict started). */
bool ik_presence_request(ik_presence *p, uint64_t now, uint8_t kind, bool sw1);

/* For the LEDs (leds.h ik_led_mode_pick). */
bool ik_presence_conflict(const ik_presence *p, uint64_t now);
bool ik_presence_granted(const ik_presence *p, uint64_t now);
bool ik_presence_pending(const ik_presence *p, uint64_t now);

#endif

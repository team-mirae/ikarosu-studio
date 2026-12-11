#include "presence.h"

#include <string.h>

void ik_presence_init(ik_presence *p) { memset(p, 0, sizeof *p); }

bool ik_presence_conflict(const ik_presence *p, uint64_t now) { return now < p->conflict_until; }
bool ik_presence_granted(const ik_presence *p, uint64_t now) { return p->granted && now < p->granted_until; }
bool ik_presence_pending(const ik_presence *p, uint64_t now) { return p->pending && now < p->pending_until; }

void ik_presence_update(ik_presence *p, uint64_t now, bool chord)
{
    if (!chord) {
        p->chord_since = 0;
        return;
    }
    if (!p->chord_since)
        p->chord_since = now ? now : 1;
    if (now - p->chord_since < PRESENCE_HOLD_MS || ik_presence_conflict(p, now) || !ik_presence_pending(p, now))
        return;
    uint8_t kind = p->pending;
    p->pending = 0;
    if (kind == PR_VIAL || kind == PR_VIAL_CRITICAL) {
        /* the grant is taken at once: Vial unlocks without resending */
        p->vial_unlocked_now = true;
        p->vial_critical_now = kind == PR_VIAL_CRITICAL;
        p->granted = 0;
        return;
    }
    p->granted = kind;
    p->granted_until = now + PRESENCE_GRANT_MS;
}

bool ik_presence_request(ik_presence *p, uint64_t now, uint8_t kind, bool sw1)
{
    if (sw1)
        return true;
    if (ik_presence_conflict(p, now))
        return false;
    if (ik_presence_granted(p, now) && p->granted == kind) {
        p->granted = 0; /* once */
        return true;
    }
    bool other = (ik_presence_pending(p, now) && p->pending != kind) ||
                 (ik_presence_granted(p, now) && p->granted != kind);
    if (other) {
        p->pending = p->granted = 0;
        p->conflict_until = now + PRESENCE_CONFLICT_MS;
        return false;
    }
    p->pending = kind;
    p->pending_until = now + PRESENCE_PENDING_MS;
    return false;
}

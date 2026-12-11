#include "failsafe_logic.h"
#include "handoff.h"

bool ik_watchdog_enter_updater(uint32_t rcc_csr, uint32_t own_word)
{
    return (rcc_csr & IK_RCC_CSR_IWDGRSTF) != 0 && own_word == IK_OWN_MAGIC;
}

void ik_usb_deadline_restart(ik_usb_deadline *d, uint64_t now_ms)
{
    d->start_ms = now_ms;
    d->configured = false;
}

void ik_usb_deadline_configured(ik_usb_deadline *d) { d->configured = true; }

/* Keyboard images (failsafe.md section 2): the 20 s count only while VBUS is present, starting again each time VBUS
 * appears; a configured device stays configured. */
void ik_usb_deadline_vbus(ik_usb_deadline *d, bool vbus, uint64_t now_ms)
{
    if (!vbus)
        d->start_ms = now_ms;
}

bool ik_usb_deadline_expired(const ik_usb_deadline *d, uint64_t now_ms)
{
    return !d->configured && now_ms - d->start_ms >= IK_USB_DEADLINE_MS;
}

bool ik_esc_enter_updater(bool first_pressed, bool second_pressed) { return first_pressed && second_pressed; }

bool ik_startup_enter_updater(bool esc1, bool esc2, bool sw6_1, bool sw6_2)
{
    return ik_esc_enter_updater(esc1, esc2) || ik_esc_enter_updater(sw6_1, sw6_2);
}

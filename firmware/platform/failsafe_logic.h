/* Pure decisions of docs/spec/failsafe.md, kept apart from the hardware so host tests can check them. */
#ifndef IK_FAILSAFE_LOGIC_H
#define IK_FAILSAFE_LOGIC_H

#include <stdbool.h>
#include <stdint.h>

#define IK_RCC_CSR_IWDGRSTF (1u << 29)
#define IK_USB_DEADLINE_MS 20000u

/* failsafe.md test vector 1: enter the updater only after our own watchdog reset. */
bool ik_watchdog_enter_updater(uint32_t rcc_csr, uint32_t own_word);

/* USB-configuration deadline (failsafe.md section 2). */
typedef struct {
    uint64_t start_ms;
    bool configured; /* once true the deadline is gone for the rest of the run */
} ik_usb_deadline;

void ik_usb_deadline_restart(ik_usb_deadline *d, uint64_t now_ms);
void ik_usb_deadline_configured(ik_usb_deadline *d);
void ik_usb_deadline_vbus(ik_usb_deadline *d, bool vbus, uint64_t now_ms);
bool ik_usb_deadline_expired(const ik_usb_deadline *d, uint64_t now_ms);

/* Esc at reset (failsafe.md section 4): both samples must read pressed. */
bool ik_esc_enter_updater(bool first_pressed, bool second_pressed);

/* Start-up check: Esc (section 4) or DIP SW6 (section 4b), each closed on both samples. */
bool ik_startup_enter_updater(bool esc1, bool esc2, bool sw6_1, bool sw6_2);

#endif

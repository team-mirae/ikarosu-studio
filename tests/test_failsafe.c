/* Test vectors of docs/spec/failsafe.md (decision table, USB deadline, Esc check) and platform.md (RCC_CSR). */
#include "../firmware/platform/failsafe_logic.h"
#include "../firmware/platform/handoff.h"
#include "check.h"

static void decision_table(void)
{
    const uint32_t IWDG = 1u << 29;
    CHECK(ik_watchdog_enter_updater(IWDG | 0x04000602u, IK_OWN_MAGIC) == true);
    CHECK(ik_watchdog_enter_updater(IWDG | 0x04000602u, 0) == false);
    CHECK(ik_watchdog_enter_updater(IWDG | 0x04000602u, IK_OWN_MAGIC ^ 1u) == false);
    CHECK(ik_watchdog_enter_updater(0x04000602u, IK_OWN_MAGIC) == false); /* e.g. SW1 while running */
    CHECK(ik_watchdog_enter_updater(0x14000602u, 0x12345678u) == false);
    /* platform.md vector 2 */
    CHECK(ik_watchdog_enter_updater(0x24000602u, IK_OWN_MAGIC) == true);
    CHECK(ik_watchdog_enter_updater(0x14000602u, IK_OWN_MAGIC) == false); /* SFTRSTF + PINRSTF */
    CHECK_EQ_U(IK_OWN_MAGIC, 0x494B5744u);
    CHECK_EQ_U(IK_HANDOFF_A_SWRST, 0xAEDEAEDEu);
    CHECK_EQ_U(IK_HANDOFF_B_STAY, 0x0D15EA5Eu);
    CHECK_EQ_U(IK_OWN_WORD_ADDR, 0x2000FFF0u);
    CHECK_EQ_U(IK_HANDOFF_A_ADDR, 0x2000FFF8u);
    CHECK_EQ_U(IK_HANDOFF_B_ADDR, 0x2000FFFCu);
}

static void usb_deadline(void)
{
    ik_usb_deadline d;
    ik_usb_deadline_restart(&d, 0);
    CHECK(!ik_usb_deadline_expired(&d, 19999));
    CHECK(ik_usb_deadline_expired(&d, 20000));
    ik_usb_deadline_restart(&d, 1000);
    CHECK(!ik_usb_deadline_expired(&d, 20999));
    ik_usb_deadline_configured(&d);
    CHECK(!ik_usb_deadline_expired(&d, 1000000)); /* gone for the rest of the run */
    /* power.md vector 5: keyboard images count only while VBUS is present */
    ik_usb_deadline v;
    ik_usb_deadline_restart(&v, 0);
    for (uint64_t t = 0; t <= 60000; t += 10) {
        ik_usb_deadline_vbus(&v, false, t);
        CHECK(!ik_usb_deadline_expired(&v, t));
    }
    for (uint64_t t = 60010; t < 80000; t += 10) { /* VBUS seen from 60,010 ms (last read without it: 60,000) */
        ik_usb_deadline_vbus(&v, true, t);
        CHECK(!ik_usb_deadline_expired(&v, t));
    }
    ik_usb_deadline_vbus(&v, true, 80000);
    CHECK(ik_usb_deadline_expired(&v, 80000)); /* 20 s after VBUS appeared */
    ik_usb_deadline_restart(&v, 0);
    ik_usb_deadline_configured(&v);
    ik_usb_deadline_vbus(&v, false, 5);
    ik_usb_deadline_vbus(&v, true, 10);
    CHECK(!ik_usb_deadline_expired(&v, 1000000)); /* configured stays configured */
    ik_usb_deadline_restart(&d, 50000);           /* AT+FAILTEST=USB */
    CHECK(!ik_usb_deadline_expired(&d, 69999));
    CHECK(ik_usb_deadline_expired(&d, 70000));
}

static void esc(void)
{
    CHECK(ik_esc_enter_updater(true, true));
    CHECK(!ik_esc_enter_updater(true, false));
    CHECK(!ik_esc_enter_updater(false, true));
    CHECK(!ik_esc_enter_updater(false, false));
    /* failsafe.md 4b: SW6 closed on both samples, independently of Esc */
    CHECK(ik_startup_enter_updater(false, false, true, true));
    CHECK(ik_startup_enter_updater(true, true, false, false));
    CHECK(!ik_startup_enter_updater(true, false, false, true));
    CHECK(!ik_startup_enter_updater(false, true, true, false));
    CHECK(!ik_startup_enter_updater(false, false, false, false));
}

int main(void)
{
    decision_table();
    usb_deadline();
    esc();
    TEST_DONE("test_failsafe");
}

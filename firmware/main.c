/*
 * ikarosu-studio diagnostic image (milestone 1, prober parity): USB CDC console, failsafe paths, I2C reads.
 * Implements the console's port (console/port.h) on top of TinyUSB and the platform layer.
 */
#include <stdbool.h>
#include <stdint.h>

#include "console/console.h"
#include "console/port.h"
#include "platform/failsafe_logic.h"
#include "platform/platform.h"
#include "platform/regs.h"
#include "tusb.h"
#if IK_QEMU
#include "platform/qemu.h"
#endif
#if IK_KEYBOARD
#include "keyboard/keyboard.h"
#endif

#ifndef IK_VERSION
#define IK_VERSION "0.1.0"
#endif

#define RX_RING 256u /* console.md: at least 128 bytes buffered while a command runs; beyond that dropped */

static ik_usb_deadline usb_deadline;
static bool usb_stopped;
static uint8_t rx_ring[RX_RING];
static unsigned rx_head, rx_tail; /* only touched from the main loop and the waits it calls */

void port_poll(void);

/* ---------------------------------------------------------------------------------------- TinyUSB glue */

void USB_IRQHandler(void) { tud_int_handler(0); }

uint32_t tusb_time_millis_api(void) { return (uint32_t)platform_now_ms(); }

/* SET_CONFIGURATION with a non-zero value: the deadline is gone for the rest of the run. */
void tud_mount_cb(void) { ik_usb_deadline_configured(&usb_deadline); }

/* ---------------------------------------------------------------------------------------------- polling */

#if IK_QEMU
static void rx_drain(void)
{
    while (qemu_uart_rx_ready()) {
        uint8_t b = qemu_uart_rx();
        unsigned next = (rx_head + 1u) % RX_RING;
        if (next == rx_tail)
            break;
        rx_ring[rx_head] = b;
        rx_head = next;
    }
}
#else
static void rx_drain(void)
{
    uint8_t buf[64];
    while (tud_cdc_available()) {
        uint32_t n = tud_cdc_read(buf, sizeof buf);
        for (uint32_t i = 0; i < n; i++) {
            unsigned next = (rx_head + 1u) % RX_RING;
            if (next == rx_tail)
                break; /* full: the rest of this packet is dropped */
            rx_ring[rx_head] = buf[i];
            rx_head = next;
        }
        if (n == 0)
            break;
    }
}

#endif

/* The one place that proves the system is alive: feeds the watchdog, runs USB, enforces the deadline. Called from
 * the main loop and from every wait inside a command, never from an interrupt (failsafe.md section 1). */
void port_poll(void)
{
    watchdog_feed();
    platform_time_check();
#if IK_QEMU
    /* QEMU build (tests/qemu, never on hardware): no USB; the console runs on USART1 (QEMU's serial0). */
#if IK_KEYBOARD
    keyboard_task();
#endif
    rx_drain();
#else
    if (!usb_stopped) {
        tud_task();
#if IK_KEYBOARD
        keyboard_task();
#endif
        rx_drain();
        tud_cdc_write_flush();
    }
#if IK_KEYBOARD
    ik_usb_deadline_vbus(&usb_deadline, keyboard_vbus(), platform_now_ms()); /* failsafe.md section 2 */
#endif
    if (ik_usb_deadline_expired(&usb_deadline, platform_now_ms()))
        ik_enter_updater();
#endif
}

/* ------------------------------------------------------------------------------------------ console port */

int port_write_line(const char *s, size_t n, uint32_t timeout_ms)
{
#if IK_QEMU
    (void)timeout_ms;
    for (size_t i = 0; i < n; i++)
        qemu_uart_tx((uint8_t)s[i]);
    qemu_uart_tx('\r');
    qemu_uart_tx('\n');
    return 0;
#endif
    uint64_t until = platform_now_ms() + timeout_ms;
    for (;;) {
        port_poll();
        if (usb_stopped || !tud_cdc_ready())
            return -1; /* disconnected: output is dropped */
        if (tud_cdc_write_available() >= n + 2u) {
            tud_cdc_write(s, (uint32_t)n);
            tud_cdc_write("\r\n", 2);
            tud_cdc_write_flush();
            return 0;
        }
        if (platform_now_ms() >= until)
            return -1;
    }
}

void port_sleep_ms(uint32_t ms)
{
    uint64_t until = platform_now_ms() + ms;
    do
        port_poll();
    while (platform_now_ms() < until);
}

uint64_t port_now_ms(void) { return platform_now_ms(); }

extern uint32_t _stack_guard;

/* The MPU stack guard is no-access; AT+DUMP of our own RAM must still "change nothing" (console.md), so guard bytes
 * are read with the MPU briefly off and interrupts masked. */
uint8_t port_read8(uint32_t addr)
{
    uint32_t guard = (uint32_t)(uintptr_t)&_stack_guard;
    if (addr - guard >= 32u)
        return *(volatile const uint8_t *)(uintptr_t)addr;
    uint32_t pm = irq_save();
    uint32_t ctrl = MPU_CTRL;
    MPU_CTRL = 0;
    __asm volatile("dsb\n isb" ::: "memory");
    uint8_t v = *(volatile const uint8_t *)(uintptr_t)addr;
    MPU_CTRL = ctrl;
    __asm volatile("dsb\n isb" ::: "memory");
    irq_restore(pm);
    return v;
}

void port_info(port_info_t *o)
{
    o->version = IK_VERSION;
    platform_uid(o->uid);
    o->flash_kib = IK_QEMU ? 256u : *(volatile const uint16_t *)(uintptr_t)FLASHSIZE_BASE;
    o->vtor = SCB_VTOR;
    o->rcc_csr = g_boot.rcc_csr;
    o->own_watchdog = g_boot.own_watchdog;
    o->optr = FLASH_OPTR;
    o->pcrop1sr = FLASH_PCROP1SR;
    o->pcrop1er = FLASH_PCROP1ER;
    o->wrp1ar = FLASH_WRP1AR;
    o->wrp1br = FLASH_WRP1BR;
    o->handoff_a = g_boot.handoff_a;
    o->handoff_b = g_boot.handoff_b;
    for (unsigned i = 0; i < 16; i++)
        o->app_record[i] = port_read8(0x08008000u + i);
}

#if IK_KEYBOARD
void port_matrix(uint16_t rows[7]) { matrix_snapshot(rows); }

void port_gpio(port_gpio_t *g)
{
    static const uint32_t ports[3] = {PERIPH_GPIOA, PERIPH_GPIOB, PERIPH_GPIOC};
    uint32_t pm = irq_save(); /* the scan runs in an interrupt: between scans no row is driven */
    for (unsigned p = 0; p < 3; p++) {
        g->idr[p] = GPIO_IDR(ports[p]);
        g->moder[p] = GPIO_MODER(ports[p]);
        g->pupdr[p] = GPIO_PUPDR(ports[p]);
        g->otyper[p] = GPIO_OTYPER(ports[p]);
        g->odr[p] = GPIO_ODR(ports[p]);
    }
    irq_restore(pm);
    matrix_raw(g->raw);
}
#endif

void port_enter_updater(void) { ik_enter_updater(); }
void port_restart(void) { ik_restart(); }

void port_failtest(port_failtest_t which)
{
    switch (which) {
    case FAILTEST_HANG: /* interrupts masked, nothing feeds the watchdog */
        __asm volatile("cpsid i\n 1: b 1b" ::: "memory");
        break;
    case FAILTEST_FAULT: /* permanently undefined instruction -> HardFault -> updater */
        __asm volatile("udf #0" ::: "memory");
        break;
    case FAILTEST_LOCKUP:
        /* FAULTMASK raises execution priority to -1, so the fault cannot be taken and the core locks up
         * deterministically; the stack pointer is made invalid as well, as failsafe.md asks. Only the watchdog
         * can end this (DECISIONS.md, D-LOCKUP). */
        __asm volatile("cpsid f\n"
                       "ldr r0, =0x60000000\n"
                       "msr msp, r0\n"
                       "udf #1\n"
                       ".ltorg" ::: "r0", "memory");
        break;
    case FAILTEST_USB: /* as if never configured */
        tud_disconnect();
        platform_usb_stop();
        usb_stopped = true;
        ik_usb_deadline_restart(&usb_deadline, platform_now_ms());
        return;
    }
    ik_enter_updater(); /* not reached */
}

/* ------------------------------------------------------------------------------------------------- main */

int main(void)
{
    console_init();
#if IK_KEYBOARD
    keyboard_init(); /* matrix pins from here on; the scan runs in the SysTick interrupt after step 8 */
#endif
#if IK_QEMU
    qemu_uart_init();
#else
    const tusb_rhport_init_t dev = {.role = TUSB_ROLE_DEVICE, .speed = TUSB_SPEED_FULL};
    if (!tusb_init(0, &dev))
        ik_enter_updater();
#endif
    ik_usb_deadline_restart(&usb_deadline, platform_now_ms());

    __asm volatile("cpsie i" ::: "memory"); /* start-up step 8 */

    for (;;) {
        port_poll();
        while (rx_tail != rx_head) {
            uint8_t b = rx_ring[rx_tail];
            rx_tail = (rx_tail + 1u) % RX_RING;
            console_rx(b);
        }
    }
}

/*
 * Vector table, reset entry and the exits to PFU's updater (docs/spec/platform.md "Start-up", "Leaving the image";
 * failsafe.md section 3).
 */
#include <stdint.h>

#include "handoff.h"
#include "platform.h"
#include "regs.h"

extern uint32_t _estack, _sidata, _sdata, _edata, _sbss, _ebss;
extern int main(void);
void SysTick_Handler(void);
void USB_IRQHandler(void);
#if IK_KEYBOARD
void EXTI9_5_IRQHandler(void); /* pointing-stick PS/2 clock (keyboard/ps2_stm32.c) */
void USART2_IRQHandler(void);  /* nRF52 link (bt/bt_stm32.c) */
#endif

__attribute__((naked, noreturn)) void Reset_Handler(void);
__attribute__((naked, noreturn)) void ik_fault(void);

/*
 * Every exception and interrupt except reset, SysTick, USB (and in the keyboard firmware EXTI9_5 and USART2) enters the updater. That covers NMI, HardFault,
 * MemManage, BusFault, UsageFault, SVCall, DebugMon, PendSV and every interrupt line this image never enables.
 */
#define FAULT ((void (*)(void))ik_fault)

#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Woverride-init" /* the range default is overridden on purpose */
__attribute__((section(".vectors"), used)) void (*const ik_vectors[16 + IRQ_COUNT])(void) = {
    [0] = (void (*)(void))&_estack,
    [1] = Reset_Handler,
    [2 ... 16 + IRQ_COUNT - 1] = FAULT,
    [15] = SysTick_Handler,
    [16 + IRQ_USB_FS] = USB_IRQHandler,
#if IK_KEYBOARD
    [16 + IRQ_EXTI9_5] = EXTI9_5_IRQHandler,
    [16 + IRQ_USART2] = USART2_IRQHandler,
#endif
};
#pragma GCC diagnostic pop

/* Start-up step 1: undo whatever the updater left running. Runs before RAM initialisation; uses no globals. */
__attribute__((used)) static void quiesce(void)
{
    for (unsigned i = 0; i < NVIC_WORDS; i++) {
        NVIC_ICER(i) = 0xFFFFFFFFu;
        NVIC_ICPR(i) = 0xFFFFFFFFu;
    }
    SYST_CSR = 0;
    SCB_ICSR = SCB_ICSR_PENDSTCLR | SCB_ICSR_PENDSVCLR;
    MPU_CTRL = 0;
    SCB_VTOR = (uint32_t)(uintptr_t)ik_vectors;
    __asm volatile("dsb\n isb" ::: "memory");
}

/* Start-up step 2. The top 16 bytes of RAM lie outside .data/.bss by the linker script, so they survive. */
__attribute__((used)) static void crt0(void)
{
    uint32_t *src = &_sidata, *dst = &_sdata;
    while (dst < &_edata)
        *dst++ = *src++;
    for (dst = &_sbss; dst < &_ebss;)
        *dst++ = 0;
}

__attribute__((used, noreturn)) static void start(void)
{
#ifdef IK_SMOKE_FAULT /* QEMU smoke test only (tests/qemu): a fault right after RAM initialisation */
    __asm volatile("udf #2");
#endif
    platform_start(); /* steps 3-7 */
    main();           /* step 8 onwards; never returns */
    ik_enter_updater();
}

void Reset_Handler(void)
{
    __asm volatile(
        "cpsid i\n"
        "movs r0, #0\n"
        "msr basepri, r0\n" /* no priority mask left over from the updater */
        "cpsie f\n"          /* nor FAULTMASK (PRIMASK stays set until start-up step 8) */
        "mrs r1, ipsr\n"     /* entered from inside an exception handler? Then SysTick and USB could never */
        "cbz r1, 1f\n"       /* run: hand back to the updater, visibly, instead of hanging (D-RESET-ENTRY) */
        "b ik_enter_updater\n"
        "1:\n"
        "msr control, r0\n" /* privileged, main stack: do not trust the updater's CONTROL */
        "isb\n"
        "ldr r0, =_estack\n"
        "msr msp, r0\n"
        "bl quiesce\n"
        "bl crt0\n"
        "bl start\n"
        "b ik_enter_updater\n"
        ".ltorg\n");
}

/*
 * Exits. Written in assembly so they need neither a valid stack nor intact RAM: a fault handler can be entered with
 * a corrupt SP. Sequence: mask interrupts, ownership word <- 0, word A, word B, system reset keeping PRIGROUP.
 */
__attribute__((naked, noreturn)) void ik_enter_updater(void)
{
    __asm volatile(
        "cpsid i\n"
        "ldr r0, =%c0\n"
        "movs r1, #0\n"
        "str r1, [r0]\n"
        "ldr r1, =%c1\n"
        "str r1, [r0, #8]\n"
        "ldr r1, =%c2\n"
        "str r1, [r0, #12]\n"
        "b ik_system_reset\n"
        ".ltorg\n" ::"i"(IK_OWN_WORD_ADDR),
        "i"(IK_HANDOFF_A_SWRST), "i"(IK_HANDOFF_B_STAY));
}

__attribute__((naked, noreturn)) void ik_restart(void)
{
    __asm volatile(
        "cpsid i\n"
        "ldr r0, =%c0\n"
        "movs r1, #0\n"
        "str r1, [r0]\n"
        "ldr r1, =%c1\n"
        "str r1, [r0, #8]\n"
        "movs r1, #0\n"
        "str r1, [r0, #12]\n"
        "b ik_system_reset\n"
        ".ltorg\n" ::"i"(IK_OWN_WORD_ADDR),
        "i"(IK_HANDOFF_A_SWRST));
}

__attribute__((naked, noreturn, used)) void ik_system_reset(void)
{
    __asm volatile(
        "dsb\n"
        "ldr r0, =0xE000ED0C\n" /* AIRCR */
        "ldr r1, [r0]\n"
        "and r1, r1, #0x700\n" /* keep PRIGROUP */
        "ldr r2, =0x05FA0004\n" /* VECTKEY | SYSRESETREQ */
        "orr r1, r1, r2\n"
        "str r1, [r0]\n"
        "dsb\n"
        "1: b 1b\n" /* wait for the reset */
        ".ltorg\n");
}

void ik_fault(void)
{
    __asm volatile("b ik_enter_updater\n");
}

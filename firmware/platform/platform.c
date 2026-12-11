/*
 * Start-up steps 3-7 (docs/spec/platform.md), clocks, SysTick time base, pins, watchdog (failsafe.md section 1),
 * Esc at reset (failsafe.md section 4) and USB preparation.
 */
#include "platform.h"

#include "failsafe_logic.h"
#include "handoff.h"
#include "regs.h"

#ifndef IK_QEMU
#define IK_QEMU 0
#endif
#ifndef IK_ESC_CHECK
#define IK_ESC_CHECK 1 /* failsafe.md section 4, "(decided, proposed)": on unless the build turns it off */
#endif

#define CORE_HZ 16000000u /* HSI16 straight to SYSCLK (DECISIONS.md, D-CLOCK) */
#define TICKS_PER_MS (CORE_HZ / 1000u)
#define TICKS_PER_US (CORE_HZ / 1000000u)

/* Before the clock is known, waits are bounded by iterations: 40,000 polls take at least ~2 ms at 80 MHz
 * (the fastest this part runs) and at most ~60 ms at the 4 MHz reset clock (DECISIONS.md, D-EARLY-WAIT). */
#define EARLY_POLLS 40000u

#define REG(addr) (*(volatile uint32_t *)(uintptr_t)(addr))

ik_boot_state g_boot;
static volatile uint64_t ms_count;

/* ----------------------------------------------------------------------------------------------- basics */

uint32_t irq_save(void)
{
    uint32_t pm;
    __asm volatile("mrs %0, primask\n cpsid i" : "=r"(pm)::"memory");
    return pm;
}

void irq_restore(uint32_t pm) { __asm volatile("msr primask, %0" ::"r"(pm) : "memory"); }

static int wait_early(volatile uint32_t *reg, uint32_t mask, uint32_t want)
{
    for (uint32_t i = 0; i < EARLY_POLLS; i++)
        if ((*reg & mask) == want)
            return 0;
    return IK_QEMU ? 0 : -1; /* QEMU's model lacks FLASH_ACR, PWR and HSI48: carry on there */
}

static int wait_us(volatile uint32_t *reg, uint32_t mask, uint32_t want, uint32_t limit_us)
{
    for (uint32_t t = 0;; t += 10) {
        if ((*reg & mask) == want)
            return 0;
        if (t >= limit_us)
            return IK_QEMU ? 0 : -1;
        platform_delay_us(10);
    }
}

static void rcc_pulse_reset(volatile uint32_t *rstr, uint32_t bit)
{
    *rstr |= bit;
    (void)*rstr;
    *rstr &= ~bit;
    (void)*rstr;
}

/* ------------------------------------------------------------------------------------------------- time */

__attribute__((weak)) void platform_tick_hook(void) {}

void SysTick_Handler(void)
{
    ms_count++;
    platform_tick_hook();
}

/* Backstop for a start in which SysTick can never interrupt (DECISIONS.md, D-TICK-CHECK): if the counter has
 * wrapped 2,000 times (2 s) while the millisecond count has not moved, time is dead and every deadline with it. */
void platform_time_check(void)
{
    static uint64_t last_ms;
    static uint32_t stale_wraps;
    if (!(SYST_CSR & SYST_CSR_COUNTFLAG)) /* reading clears the flag */
        return;
    uint64_t now = platform_now_ms();
    if (now != last_ms) {
        last_ms = now;
        stale_wraps = 0;
    } else if (++stale_wraps >= 2000u) {
        ik_enter_updater();
    }
}

uint64_t platform_now_ms(void)
{
    uint32_t pm = irq_save();
    uint64_t v = ms_count;
    irq_restore(pm);
    return v;
}

void platform_delay_us(uint32_t us)
{
    uint32_t left = us * TICKS_PER_US;
    uint32_t prev = SYST_CVR;
    while (left) {
        uint32_t now = SYST_CVR;
        uint32_t step = prev >= now ? prev - now : prev + TICKS_PER_MS - now; /* counts down, wraps at reload */
        prev = now;
        if (step >= left)
            break;
        left -= step;
    }
}

/* ------------------------------------------------------------------------------------------------- pins */

void pin_config(const ik_pin *p)
{
    uint32_t pm = irq_save();
    unsigned two = 2u * p->pin;
    if (p->level)
        GPIO_BSRR(p->port) = 1u << p->pin;
    else
        GPIO_BSRR(p->port) = 1u << (p->pin + 16u);
    GPIO_OTYPER(p->port) = (GPIO_OTYPER(p->port) & ~(1u << p->pin)) | ((p->od & 1u) << p->pin);
    GPIO_OSPEEDR(p->port) = (GPIO_OSPEEDR(p->port) & ~(3u << two)) | ((p->speed & 3u) << two);
    GPIO_PUPDR(p->port) = (GPIO_PUPDR(p->port) & ~(3u << two)) | ((p->pull & 3u) << two);
    if (p->pin < 8)
        GPIO_AFRL(p->port) = (GPIO_AFRL(p->port) & ~(0xFu << (4u * p->pin))) | ((p->af & 0xFu) << (4u * p->pin));
    else
        GPIO_AFRH(p->port) =
            (GPIO_AFRH(p->port) & ~(0xFu << (4u * (p->pin - 8u)))) | ((p->af & 0xFu) << (4u * (p->pin - 8u)));
    GPIO_MODER(p->port) = (GPIO_MODER(p->port) & ~(3u << two)) | ((p->mode & 3u) << two);
    irq_restore(pm);
}

void pin_reset_state(uint32_t port, unsigned pin)
{
    const ik_pin p = {port, pin, GPIO_MODE_ANALOG, 0, 0, GPIO_PULL_NONE, 0, 0};
    pin_config(&p);
}

/* -------------------------------------------------------------------------------------------- identity */

void platform_uid(uint8_t out[12])
{
    for (unsigned i = 0; i < 12; i++) /* QEMU maps no system memory: a made-up UID there */
        out[i] = IK_QEMU ? (uint8_t)(0xA0u + i) : *(volatile const uint8_t *)(uintptr_t)(UID_BASE + i);
}

void platform_uid_hex(char out[25])
{
    static const char hex[] = "0123456789abcdef";
    uint8_t u[12];
    platform_uid(u);
    for (unsigned i = 0; i < 12; i++) {
        out[2 * i] = hex[u[i] >> 4];
        out[2 * i + 1] = hex[u[i] & 0xFu];
    }
    out[24] = 0;
}

/* ------------------------------------------------------------------------------------------------- random */

int platform_random(uint8_t *out, unsigned n)
{
    if (!(RCC_AHB2ENR & RCC_AHB2_RNG)) {
        rcc_pulse_reset(&RCC_AHB2RSTR, RCC_AHB2_RNG);
        RCC_AHB2ENR |= RCC_AHB2_RNG;
        (void)RCC_AHB2ENR;
        RNG_CR = RNG_CR_RNGEN;
    }
    unsigned zeros = 0;
    while (n) {
        uint32_t t = 0;
        while (!(RNG_SR & RNG_SR_DRDY)) { /* a 32-bit word every few microseconds */
            if ((RNG_SR & (RNG_SR_CECS | RNG_SR_SECS)) || t >= 10000u)
                return -1;
            platform_delay_us(10);
            t += 10;
        }
        if (RNG_SR & (RNG_SR_CECS | RNG_SR_SECS))
            return -1;
        uint32_t v = RNG_DR;
        if (v == 0) { /* RM0394: a zero word can follow a seed error; never use it */
            if (++zeros > 8)
                return -1;
            continue;
        }
        for (unsigned i = 0; i < 4 && n; i++, n--)
            *out++ = (uint8_t)(v >> (8 * i));
    }
    return 0;
}

/* ---------------------------------------------------------------------------------------------- watchdog */

/* LSI 32 kHz / 64 = 500 Hz; 4,000 counts = 8.0 s nominal (failsafe.md: 7-9 s with LSI tolerance). */
#define IWDG_PR_DIV64 4u
#define IWDG_RELOAD 3999u

static void watchdog_arm_begin(void)
{
    IWDG_KR = IWDG_KEY_START; /* starts LSI and the counter; harmless if already running */
    IWDG_KR = IWDG_KEY_UNLOCK;
    IWDG_PR = IWDG_PR_DIV64;
    IWDG_RLR = IWDG_RELOAD;
    IWDG_KR = IWDG_KEY_FEED;
}

/* After the clock is known: wait up to 10 ms for the prescaler/reload update, then carry on regardless. */
static void watchdog_arm_finish(void)
{
    (void)wait_us(&IWDG_SR, IWDG_SR_PVU | IWDG_SR_RVU | IWDG_SR_WVU, 0, 10000u);
    IWDG_KR = IWDG_KEY_FEED;
}

void watchdog_feed(void) { IWDG_KR = IWDG_KEY_FEED; }

/* ------------------------------------------------------------------------------------------------ clocks */

static int clocks_init(void)
{
    /* 4 wait states suit any clock this part can run, so the switch is safe whatever the updater left. */
    FLASH_ACR = (FLASH_ACR & ~FLASH_ACR_LATENCY_MASK) | 4u | FLASH_ACR_PRFTEN | FLASH_ACR_ICEN | FLASH_ACR_DCEN;
    if (wait_early(&FLASH_ACR, FLASH_ACR_LATENCY_MASK, 4u))
        return -1;

    RCC_CR |= RCC_CR_HSION;
    if (wait_early(&RCC_CR, RCC_CR_HSIRDY, RCC_CR_HSIRDY))
        return -1;
    RCC_CFGR &= ~(RCC_CFGR_HPRE_MASK | RCC_CFGR_PPRE1_MASK | RCC_CFGR_PPRE2_MASK);
    RCC_CFGR = (RCC_CFGR & ~RCC_CFGR_SW_MASK) | RCC_CFGR_SW_HSI16;
    if (wait_early(&RCC_CFGR, RCC_CFGR_SWS_MASK, RCC_CFGR_SWS_HSI16))
        return -1;
    RCC_CIER = 0; /* no clock interrupts */

    /* SysTick: 1 ms from the core clock. Its interrupt fires only once main() unmasks interrupts. */
    SYST_RVR = TICKS_PER_MS - 1u;
    SYST_CVR = 0;
    SYST_CSR = SYST_CSR_CLKSOURCE | SYST_CSR_TICKINT | SYST_CSR_ENABLE;
    /* SysTick at the lowest priority, so USB (priority 0) always preempts work done in the tick (the matrix
     * scan of the keyboard firmware). */
    SCB_SHPR3 = (SCB_SHPR3 & 0x00FFFFFFu) | 0xF0000000u;

    /* Voltage range 1 (needed for the 48 MHz USB clock) before the wait states come down: in range 2, 16 MHz
     * would need more than one. Then VDDUSB valid. */
    RCC_APB1ENR1 |= RCC_APB1_PWR;
    (void)RCC_APB1ENR1;
    PWR_CR1 = (PWR_CR1 & ~PWR_CR1_VOS_MASK) | PWR_CR1_VOS_RANGE1;
    if (wait_us(&PWR_SR2, PWR_SR2_VOSF, 0, 100000u))
        return -1;
    PWR_CR2 |= PWR_CR2_USV;

    /* 16 MHz in range 1: one wait state (zero would do up to 16 MHz; one leaves margin for HSI16 tolerance). */
    FLASH_ACR = (FLASH_ACR & ~FLASH_ACR_LATENCY_MASK) | 1u;

    /* USB clock: HSI48, trimmed by the CRS from USB start-of-frame. */
    RCC_CRRCR |= RCC_CRRCR_HSI48ON;
    if (wait_us(&RCC_CRRCR, RCC_CRRCR_HSI48RDY, RCC_CRRCR_HSI48RDY, 100000u))
        return -1;
    RCC_CCIPR &= ~RCC_CCIPR_CLK48SEL_MASK;
    if (IK_QEMU)
        return 0; /* no CRS in QEMU's model (an access faults) */
    rcc_pulse_reset(&RCC_APB1RSTR1, RCC_APB1_CRS);
    RCC_APB1ENR1 |= RCC_APB1_CRS;
    (void)RCC_APB1ENR1;
    CRS_CFGR = (CRS_CFGR & ~CRS_CFGR_SYNCSRC_MASK) | CRS_CFGR_SYNCSRC_USB;
    CRS_CR |= CRS_CR_AUTOTRIMEN | CRS_CR_CEN;
    return 0;
}

/* ------------------------------------------------------------------------------------------ stack guard */

extern uint32_t _stack_guard; /* 32-byte aligned, 32 bytes, from the linker script */

/* failsafe.md section 3: an MPU no-access region below the stack turns an overflow into a fault (-> updater). */
static void stack_guard_init(void)
{
    for (uint32_t r = 0; r < 8; r++) { /* regions the updater may have left enabled */
        MPU_RNR = r;
        MPU_RASR = 0;
    }
    MPU_RNR = 0;
    MPU_RBAR = (uint32_t)(uintptr_t)&_stack_guard;
    MPU_RASR = MPU_RASR_XN | MPU_RASR_SIZE(5) | MPU_RASR_ENABLE; /* 32 bytes, AP = no access */
    MPU_CTRL = MPU_CTRL_PRIVDEFENA | MPU_CTRL_ENABLE;
    __asm volatile("dsb\n isb" ::: "memory");
}

/* ------------------------------------------------------------------------- Esc and DIP SW6 at start-up */

/* One matrix position: column input with pull-up, row driven low open-drain, at least 50 us, low = closed. Rows are
 * driven one at a time, so a closed switch on another row cannot be read as this position. Both pins are left
 * analog afterwards; PA15 (reset state: JTDI alternate function with pull-up) is restored by an RCC reset of
 * GPIOA after the check. */
static bool sample(uint32_t row_port, unsigned row_pin, uint32_t col_port, unsigned col_pin)
{
    const ik_pin col = {col_port, col_pin, GPIO_MODE_INPUT, 0, 0, GPIO_PULL_UP, 0, 0};
    const ik_pin row = {row_port, row_pin, GPIO_MODE_OUTPUT, 1, 0, GPIO_PULL_NONE, 0, 0};
    pin_config(&col);
    pin_config(&row);
    platform_delay_us(100);
    bool closed = (GPIO_IDR(col_port) & (1u << col_pin)) == 0;
    pin_reset_state(row_port, row_pin);
    pin_reset_state(col_port, col_pin);
    return closed;
}

/* Esc = (0,0): row 0 PB15, column 0 PC15 (failsafe.md section 4).
 * SW6 = (6,5): row 6 PA15, column 5 PC10 (failsafe.md section 4b, matrix.md "DIP switches"). */
__attribute__((unused)) static bool esc_closed(void) { return sample(PERIPH_GPIOB, 15, PERIPH_GPIOC, 15); }
static bool sw6_closed(void) { return sample(PERIPH_GPIOA, 15, PERIPH_GPIOC, 10); }
/* SW2 = (6,1): row 6 PA15, column 1 PC14 (matrix.md "DIP switches"); only the keyboard firmware uses it. */
static bool sw2_closed(void) { return sample(PERIPH_GPIOA, 15, PERIPH_GPIOC, 14); }

static void startup_switch_check(void)
{
    bool esc1 = false, esc2 = false;
#if IK_ESC_CHECK
    esc1 = esc_closed();
#endif
    bool sw6_1 = sw6_closed();
    bool sw2_1 = sw2_closed();
    platform_delay_us(20000); /* samples at least 20 ms apart */
#if IK_ESC_CHECK
    esc2 = esc_closed();
#endif
    bool sw6_2 = sw6_closed();
    g_boot.sw2 = (sw2_1 && sw2_closed()) || IK_QEMU; /* both samples must agree; QEMU: console always */
    rcc_pulse_reset(&RCC_AHB2RSTR, RCC_AHB2_GPIOA); /* PA15 back to its reset state */
    if (ik_startup_enter_updater(esc1, esc2, sw6_1, sw6_2))
        ik_enter_updater();
}

/* ------------------------------------------------------------------------------------------------- USB */

void platform_usb_prepare(void)
{
    rcc_pulse_reset(&RCC_AHB2RSTR, RCC_AHB2_GPIOA);
    RCC_AHB2ENR |= RCC_AHB2_GPIOA;
    (void)RCC_AHB2ENR;
    rcc_pulse_reset(&RCC_APB1RSTR1, RCC_APB1_USBFS); /* also turns the D+ pull-up off */
    RCC_APB1ENR1 |= RCC_APB1_USBFS;
    (void)RCC_APB1ENR1;
    /* PA11 = D-, PA12 = D+: alternate function 10, very high speed, no pull */
    const ik_pin dm = {PERIPH_GPIOA, 11, GPIO_MODE_AF, 0, 3, GPIO_PULL_NONE, 10, 0};
    const ik_pin dp = {PERIPH_GPIOA, 12, GPIO_MODE_AF, 0, 3, GPIO_PULL_NONE, 10, 0};
    pin_config(&dm);
    pin_config(&dp);
    platform_delay_us(50000); /* detach visible to the host: spec minimum 10 ms */
}

void platform_usb_stop(void)
{
    uint32_t pm = irq_save();
    NVIC_ICER(IRQ_USB_FS >> 5) = 1u << (IRQ_USB_FS & 31u);
    RCC_APB1RSTR1 |= RCC_APB1_USBFS; /* held in reset: pull-up off, peripheral stopped */
    (void)RCC_APB1RSTR1;
    NVIC_ICPR(IRQ_USB_FS >> 5) = 1u << (IRQ_USB_FS & 31u);
    irq_restore(pm);
}

/* ------------------------------------------------------------------------------------------- start-up */

void platform_start(void)
{
    /* 3. Capture reset state; clear the flags and the hand-over words. */
    g_boot.rcc_csr = RCC_CSR;
    RCC_CSR |= RCC_CSR_RMVF;
    g_boot.handoff_a = REG(IK_HANDOFF_A_ADDR);
    g_boot.handoff_b = REG(IK_HANDOFF_B_ADDR);
    REG(IK_HANDOFF_A_ADDR) = 0;
    REG(IK_HANDOFF_B_ADDR) = 0;

    /* 4. Watchdog decision, then arm, before anything that can wait on hardware. */
    g_boot.own_watchdog = ik_watchdog_enter_updater(g_boot.rcc_csr, REG(IK_OWN_WORD_ADDR));
    if (g_boot.own_watchdog)
        ik_enter_updater();
    watchdog_arm_begin();
    REG(IK_OWN_WORD_ADDR) = IK_OWN_MAGIC;

    /* 5. Clocks. */
    if (clocks_init())
        ik_enter_updater();
    watchdog_arm_finish();
    SCB_CCR |= SCB_CCR_DIV_0_TRP; /* a division by zero is a bug: fault -> updater */
    stack_guard_init();

    /* GPIOA, B and C from reset (matrix pins of the start-up check, the I2C pair, USB). */
    rcc_pulse_reset(&RCC_AHB2RSTR, RCC_AHB2_GPIOA | RCC_AHB2_GPIOB | RCC_AHB2_GPIOC);
    RCC_AHB2ENR |= RCC_AHB2_GPIOA | RCC_AHB2_GPIOB | RCC_AHB2_GPIOC;
    (void)RCC_AHB2ENR;

    /* 6. Esc and DIP SW6 at start-up. */
    startup_switch_check();

    /* 7. USB from reset, pull-up off long enough for the host to see a detach. */
    platform_usb_prepare();
    watchdog_feed();
}

/* VBUS sense and battery measurement (docs/spec/power.md). PC5: digital input, no pull, high = USB power, debounced
 * by two equal reads 10 ms apart. Battery: PD2 (open-drain, low = divider on) for 10 ms, then ten 10-bit ADC1
 * channel 5 (PA0) conversions at the longest sample time; every wait is bounded. A state machine stepped from the
 * main loop, so the 10 ms settling time holds nothing up. */
#include "bt_hw.h"

#include "../platform/platform.h"
#include "../platform/regs.h"
#include "bt.h"

#ifndef IK_QEMU
#define IK_QEMU 0
#endif

#define PERIPH_GPIOD 0x48000C00u
#define RCC_AHB2_GPIOD (1u << 3)
#define RCC_AHB2_ADC (1u << 13)
#define ADC1 0x50040000u
#define ADC_ISR REG32(ADC1 + 0x00u)
#define ADC_CR REG32(ADC1 + 0x08u)
#define ADC_CFGR REG32(ADC1 + 0x0Cu)
#define ADC_SMPR1 REG32(ADC1 + 0x14u)
#define ADC_SQR1 REG32(ADC1 + 0x30u)
#define ADC_DR REG32(ADC1 + 0x40u)
#define ADC_CCR REG32(ADC1 + 0x308u)
#define ISR_ADRDY (1u << 0)
#define ISR_EOC (1u << 2)
#define CR_ADEN (1u << 0)
#define CR_ADSTART (1u << 2)
#define CR_ADVREGEN (1u << 28)
#define CR_DEEPPWD (1u << 29)
#define CR_ADCAL (1u << 31)

#define DEBOUNCE_MS 10u
#define SETTLE_MS 10u
#define PERIOD_MS 30000u

static bool vbus, vbus_last_read;
static uint64_t vbus_read_at;
static enum { IDLE, SETTLING } state;
static uint64_t settle_from, next_at, measured_at;
static bool requested, adc_ready, adc_failed;
static uint16_t cv;
static unsigned m_last;

static bool pc5(void) { return (GPIO_IDR(PERIPH_GPIOC) >> 5) & 1u; }

static void pd2(int low)
{
    const ik_pin p = {PERIPH_GPIOD, 2, GPIO_MODE_OUTPUT, 1, 0, GPIO_PULL_NONE, 0, low ? 0u : 1u};
    pin_config(&p);
}

static int wait_flag(volatile uint32_t *reg, uint32_t mask, uint32_t want)
{
    for (unsigned t = 0; t < 1000u; t += 10u) { /* 1 ms */
        if ((*reg & mask) == want)
            return 0;
        platform_delay_us(10);
    }
    return -1;
}

/* RM0394 power-up, calibration and enable; once. */
static int adc_init(void)
{
    RCC_AHB2RSTR |= RCC_AHB2_ADC;
    (void)RCC_AHB2RSTR;
    RCC_AHB2RSTR &= ~RCC_AHB2_ADC;
    RCC_AHB2ENR |= RCC_AHB2_ADC;
    (void)RCC_AHB2ENR;
    ADC_CCR = (ADC_CCR & ~(3u << 16)) | (1u << 16); /* CKMODE: HCLK / 1 (16 MHz) */
    ADC_CR = (ADC_CR & ~(CR_DEEPPWD)) | CR_ADVREGEN;
    platform_delay_us(30); /* regulator start-up: 20 us */
    ADC_CR |= CR_ADCAL;
    if (wait_flag(&ADC_CR, CR_ADCAL, 0))
        return -1;
    platform_delay_us(10);
    ADC_ISR = ISR_ADRDY;
    ADC_CR |= CR_ADEN;
    if (wait_flag(&ADC_ISR, ISR_ADRDY, ISR_ADRDY))
        return -1;
    ADC_CFGR = (ADC_CFGR & ~(3u << 3)) | (1u << 3); /* 10-bit */
    ADC_SMPR1 = (ADC_SMPR1 & ~(7u << 15)) | (6u << 15); /* channel 5: 247.5 cycles */
    ADC_SQR1 = 5u << 6;                                 /* one conversion, channel 5 */
    return 0;
}

static int convert(uint16_t *out)
{
    ADC_CR |= CR_ADSTART;
    if (wait_flag(&ADC_ISR, ISR_EOC, ISR_EOC))
        return -1;
    *out = (uint16_t)(ADC_DR & 0x3FFu);
    return 0;
}

void power_init(void)
{
    RCC_AHB2ENR |= RCC_AHB2_GPIOD;
    (void)RCC_AHB2ENR;
    const ik_pin p = {PERIPH_GPIOC, 5, GPIO_MODE_INPUT, 0, 0, GPIO_PULL_NONE, 0, 0};
    pin_config(&p);
    platform_delay_us(10);
    vbus = vbus_last_read = IK_QEMU ? true : pc5(); /* QEMU: no PC5 and no ADC; counts as USB power */
}

void power_task(uint64_t now)
{
    if (IK_QEMU)
        return;
    if (now - vbus_read_at >= DEBOUNCE_MS) {
        vbus_read_at = now;
        bool r = pc5();
        if (r == vbus_last_read)
            vbus = r;
        vbus_last_read = r;
    }
    if (state == SETTLING) {
        if (now - settle_from < SETTLE_MS)
            return;
        uint16_t s[10];
        int ok = 0;
        for (unsigned i = 0; i < 10 && ok == 0; i++)
            ok = convert(&s[i]);
        pd2(0);
        state = IDLE;
        measured_at = now;
        next_at = now + PERIOD_MS;
        if (ok == 0) {
            m_last = ik_batt_m(s);
            cv = ik_batt_cv(m_last);
        } /* an ADC timeout abandons the measurement; the last value stays */
        return;
    }
    if (vbus || adc_failed)
        return;
    if (!requested && now < next_at)
        return;
    requested = false;
    if (!adc_ready) {
        if (adc_init()) {
            adc_failed = true;
            return;
        }
        adc_ready = true;
    }
    pd2(1);
    settle_from = now;
    state = SETTLING;
}

bool power_vbus(void) { return vbus; }
uint16_t power_batt_cv(void) { return cv; }
unsigned power_batt_m(void) { return m_last; }
uint64_t power_batt_at(void) { return measured_at; }
void power_measure_request(void) { requested = true; }

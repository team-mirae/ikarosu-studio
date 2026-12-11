/*
 * Pointing-stick PS/2 link on the STM32 (docs/spec/stick.md "Pins and electrical", "PS/2 link"): PB5 clock, PB4
 * data, PA1 power enable (low = on). The stick_hw_* functions of keyboard/stick.h.
 *
 * Both lines and PA1 are open-drain outputs from start-up on and are only ever changed through BSRR (bit set =
 * released, bit reset = pulled low). Nothing here writes MODER after start-up, so the edge interrupt cannot race the
 * matrix scan's and the I2C layer's read-modify-writes of GPIOB's MODER.
 *
 * Reception: EXTI line 5 on PB5 falling edges, priority above USB, samples PB4 first thing (stick.md: within 20 us
 * of the edge). Time inside a frame comes from the DWT cycle counter (core clock, 16 MHz).
 */
#include "../platform/platform.h"
#include "../platform/regs.h"
#include "stick.h"

#define PIN_DATA 4u
#define PIN_CLK 5u
#define PIN_POWER 1u /* PA1 */

#define RCC_APB2ENR REG32(PERIPH_RCC + 0x60u)
#define RCC_APB2_SYSCFG (1u << 0)
#define SYSCFG_EXTICR2 REG32(0x40010000u + 0x0Cu) /* EXTI4-7 */
#define EXTI_IMR1 REG32(0x40010400u + 0x00u)
#define EXTI_RTSR1 REG32(0x40010400u + 0x08u)
#define EXTI_FTSR1 REG32(0x40010400u + 0x0Cu)
#define EXTI_PR1 REG32(0x40010400u + 0x14u)
#define NVIC_IPR(n) (*(volatile uint8_t *)(uintptr_t)(NVIC_IPR_BASE + (n)))

#define DEMCR REG32(0xE000EDFCu)
#define DEMCR_TRCENA (1u << 24)
#define DWT_CTRL REG32(0xE0001000u)
#define DWT_CYCCNT REG32(0xE0001004u)
#define DWT_LAR REG32(0xE0001FB0u)

#define CYCLES_PER_US 16u
#define US(n) ((uint32_t)(n) * CYCLES_PER_US)

#define RXQ 64u
static volatile uint8_t q_byte[RXQ];
static volatile uint32_t q_ms[RXQ]; /* low 32 bits of the arrival time in ms */
static volatile unsigned q_head, q_tail;
static volatile bool q_over;
static volatile uint32_t frame_errors, edges, bytes;
static unsigned send_fail;
static volatile unsigned bitn;
static volatile uint16_t shift;
static volatile uint32_t last_edge;

static inline void clk(int level) { GPIO_BSRR(PERIPH_GPIOB) = level ? 1u << PIN_CLK : 1u << (PIN_CLK + 16u); }
static inline void data(int level) { GPIO_BSRR(PERIPH_GPIOB) = level ? 1u << PIN_DATA : 1u << (PIN_DATA + 16u); }
static inline int clk_in(void) { return (GPIO_IDR(PERIPH_GPIOB) >> PIN_CLK) & 1u; }
static inline int data_in(void) { return (GPIO_IDR(PERIPH_GPIOB) >> PIN_DATA) & 1u; }

static void frame_error(void)
{
    frame_errors++;
    bitn = 0;
}

void EXTI9_5_IRQHandler(void)
{
    uint32_t idr = GPIO_IDR(PERIPH_GPIOB); /* sample data first */
    EXTI_PR1 = 1u << PIN_CLK;
    uint32_t now = DWT_CYCCNT;
    edges++;
    unsigned bit = (idr >> PIN_DATA) & 1u;
    if (bitn && now - last_edge > US(250)) /* a gap ends the partial frame */
        frame_error();
    last_edge = now;
    if (bitn == 0) {
        if (bit) { /* start bit must be 0 */
            frame_error();
            return;
        }
        shift = 0;
        bitn = 1;
        return;
    }
    if (bitn <= 9) { /* d0..d7, parity */
        shift |= (uint16_t)(bit << (bitn - 1u));
        bitn++;
        return;
    }
    /* stop bit */
    bitn = 0;
    unsigned ones = 0;
    for (unsigned i = 0; i < 9; i++)
        ones += (shift >> i) & 1u;
    if (!bit || !(ones & 1u)) {
        frame_error();
        return;
    }
    unsigned next = (q_head + 1u) % RXQ;
    if (next == q_tail) {
        q_over = true;
        q_head = q_tail; /* empty the queue (stick.md "Receive queue") */
        return;
    }
    bytes++;
    q_byte[q_head] = (uint8_t)shift;
    q_ms[q_head] = (uint32_t)platform_now_ms();
    q_head = next;
}

/* Board start-up: stick off, both lines released, interrupt configured but masked, priorities set. */
void ps2_init(void)
{
    const ik_pin power = {PERIPH_GPIOA, PIN_POWER, GPIO_MODE_OUTPUT, 1, 0, GPIO_PULL_NONE, 0, 1};
    const ik_pin d = {PERIPH_GPIOB, PIN_DATA, GPIO_MODE_OUTPUT, 1, 0, GPIO_PULL_NONE, 0, 1};
    const ik_pin c = {PERIPH_GPIOB, PIN_CLK, GPIO_MODE_OUTPUT, 1, 0, GPIO_PULL_NONE, 0, 1};
    pin_config(&power); /* level (released) before mode (pins.md) */
    pin_config(&d);
    pin_config(&c);

    DWT_LAR = 0xC5ACCE55u; /* software lock, where implemented */
    DEMCR |= DEMCR_TRCENA;
    DWT_CYCCNT = 0;
    DWT_CTRL |= 1u;

    RCC_APB2ENR |= RCC_APB2_SYSCFG;
    (void)RCC_APB2ENR;
    SYSCFG_EXTICR2 = (SYSCFG_EXTICR2 & ~(0xFu << 4)) | (1u << 4); /* EXTI5 <- port B */
    EXTI_IMR1 &= ~(1u << PIN_CLK);
    EXTI_RTSR1 &= ~(1u << PIN_CLK);
    EXTI_FTSR1 |= 1u << PIN_CLK;
    EXTI_PR1 = 1u << PIN_CLK;
    /* PS/2 sampling above USB (stick.md: 20 us); SysTick stays lowest. */
    NVIC_IPR(IRQ_EXTI9_5) = 0x00;
    NVIC_IPR(IRQ_USB_FS) = 0x40;
    NVIC_ICPR(IRQ_EXTI9_5 >> 5) = 1u << (IRQ_EXTI9_5 & 31u);
    NVIC_ISER(IRQ_EXTI9_5 >> 5) = 1u << (IRQ_EXTI9_5 & 31u);
}

void stick_hw_rx(bool on)
{
    EXTI_IMR1 &= ~(1u << PIN_CLK);
    bitn = 0;
    q_tail = q_head;
    EXTI_PR1 = 1u << PIN_CLK;
    if (on)
        EXTI_IMR1 |= 1u << PIN_CLK;
}

void stick_hw_power(bool on)
{
    if (!on) {
        stick_hw_rx(false);
        clk(1);
        data(1);
    }
    GPIO_BSRR(PERIPH_GPIOA) = on ? 1u << (PIN_POWER + 16u) : 1u << PIN_POWER;
}

bool stick_hw_get(uint8_t *b, uint64_t *t_ms)
{
    if (q_tail == q_head)
        return false;
    unsigned i = q_tail;
    *b = q_byte[i];
    uint64_t now = platform_now_ms();
    *t_ms = now - (uint32_t)((uint32_t)now - q_ms[i]); /* widen the stored low 32 bits */
    q_tail = (i + 1u) % RXQ;
    return true;
}

uint32_t stick_hw_frame_errors(void) { return frame_errors; }
uint32_t stick_hw_edges(void) { return edges; }
uint32_t stick_hw_bytes(void) { return bytes; }
unsigned stick_hw_send_fail(void) { return send_fail; }

bool stick_hw_overflowed(void)
{
    bool o = q_over;
    q_over = false;
    return o;
}

/* Waits until the clock (or data) line reads `level`, at most `limit` cycles. */
static bool wait_line(int (*in)(void), int level, uint32_t limit)
{
    uint32_t t0 = DWT_CYCCNT;
    /* The iteration bound is a backstop should the cycle counter not run: each pass takes several cycles. */
    for (uint32_t n = 0; in() != level; n++)
        if (DWT_CYCCNT - t0 > limit || n > limit)
            return false;
    return true;
}

int stick_hw_send(uint8_t b)
{
    EXTI_IMR1 &= ~(1u << PIN_CLK);
    bitn = 0;
    unsigned ones = 0;
    for (unsigned i = 0; i < 8; i++)
        ones += (b >> i) & 1u;
    unsigned parity = (ones & 1u) ? 0u : 1u; /* odd parity */

    clk(0); /* inhibit */
    platform_delay_us(150);
    data(0); /* request to send: the start bit */
    clk(1);
    bool ok = wait_line(clk_in, 0, US(15000)); /* the device starts clocking within 15 ms */
    unsigned stage = ok ? 0u : 1u;
    if (ok) {
        uint32_t pm = irq_save(); /* the rest of the frame is at most ~2 ms */
        for (unsigned i = 0; ok && i < 9; i++) {
            data(i < 8 ? (b >> i) & 1u : parity);
            ok = wait_line(clk_in, 1, US(250)) && wait_line(clk_in, 0, US(250));
        }
        if (!ok)
            stage = 2;
        if (ok) {
            data(1); /* stop bit */
            ok = wait_line(data_in, 0, US(250)) && wait_line(clk_in, 0, US(250)); /* ack */
            ok = ok && wait_line(clk_in, 1, US(250)) && wait_line(data_in, 1, US(250));
            if (!ok)
                stage = 3;
        }
        irq_restore(pm);
    }
    clk(1);
    data(1);
    send_fail = stage;
    stick_hw_rx(true);
    return ok ? 0 : -1;
}

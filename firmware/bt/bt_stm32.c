/* USART2 to the nRF52 (PA2 TX, PA3 RX, AF7, 115200 8N1) and PB6, the nRF52's wake line (bluetooth.md "Pins",
 * "Physical link"). Receive and transmit run from the USART2 interrupt through two 256-byte rings; the main loop
 * drains the receive ring into the portable link (bt.c). */
#include "bt_hw.h"

#include "../platform/platform.h"
#include "../platform/regs.h"
#include "bt.h"

#define USART2_BASE 0x40004400u
#define U_CR1 REG32(USART2_BASE + 0x00u)
#define U_CR3 REG32(USART2_BASE + 0x08u)
#define U_BRR REG32(USART2_BASE + 0x0Cu)
#define U_ISR REG32(USART2_BASE + 0x1Cu)
#define U_ICR REG32(USART2_BASE + 0x20u)
#define U_RDR REG32(USART2_BASE + 0x24u)
#define U_TDR REG32(USART2_BASE + 0x28u)
#define CR1_UE (1u << 0)
#define CR1_RE (1u << 2)
#define CR1_TE (1u << 3)
#define CR1_RXNEIE (1u << 5)
#define CR1_TXEIE (1u << 7)
#define CR3_EIE (1u << 0)
#define ISR_ERR 0x0Fu /* PE FE NE ORE */
#define ISR_RXNE (1u << 5)
#define ISR_TXE (1u << 7)
#define RCC_APB1_USART2 (1u << 17)
#define NVIC_IPR(n) (*(volatile uint8_t *)(uintptr_t)(NVIC_IPR_BASE + (n)))
#define PCLK1_HZ 16000000u /* HSI16, no APB prescaler (platform.c) */

#define RING 256u
static volatile uint8_t rx_ring[RING], tx_ring[RING];
static volatile unsigned rx_head, rx_tail, tx_head, tx_tail;
static volatile uint32_t hw_errors;

void USART2_IRQHandler(void)
{
    uint32_t isr = U_ISR;
    if (isr & ISR_ERR) {
        U_ICR = ISR_ERR;
        hw_errors++;
    }
    if (isr & ISR_RXNE) {
        uint8_t b = (uint8_t)U_RDR;
        unsigned next = (rx_head + 1u) % RING;
        if (next != rx_tail) {
            rx_ring[rx_head] = b;
            rx_head = next;
        } else {
            hw_errors++; /* ring full: byte lost, counted like an overrun */
        }
    }
    if ((U_CR1 & CR1_TXEIE) && (isr & ISR_TXE)) {
        if (tx_tail != tx_head) {
            U_TDR = tx_ring[tx_tail];
            tx_tail = (tx_tail + 1u) % RING;
        } else {
            U_CR1 &= ~CR1_TXEIE;
        }
    }
}

int bt_port_tx(const uint8_t *f, unsigned n)
{
    uint32_t pm = irq_save();
    unsigned used = (tx_head + RING - tx_tail) % RING;
    if (used + n >= RING) {
        irq_restore(pm);
        return -1; /* whole frame or nothing */
    }
    for (unsigned i = 0; i < n; i++) {
        tx_ring[tx_head] = f[i];
        tx_head = (tx_head + 1u) % RING;
    }
    U_CR1 |= CR1_TXEIE;
    irq_restore(pm);
    return 0;
}

void bt_port_pb6(int low)
{
    /* open-drain, no pull; the output bit is set before the mode, so the pin is never driven high */
    const ik_pin p = {PERIPH_GPIOB, 6, GPIO_MODE_OUTPUT, 1, 0, GPIO_PULL_NONE, 0, low ? 0u : 1u};
    pin_config(&p);
}

void bt_hw_init(void)
{
    RCC_APB1RSTR1 |= RCC_APB1_USART2;
    (void)RCC_APB1RSTR1;
    RCC_APB1RSTR1 &= ~RCC_APB1_USART2;
    RCC_APB1ENR1 |= RCC_APB1_USART2;
    (void)RCC_APB1ENR1;
    U_BRR = (PCLK1_HZ + 57600u) / 115200u; /* 139: 0.08 % fast */
    U_CR3 = CR3_EIE;
    U_CR1 = CR1_UE | CR1_RE | CR1_TE | CR1_RXNEIE;
    /* pins after the UART is configured, so PA2 goes straight to idle-high */
    const ik_pin tx = {PERIPH_GPIOA, 2, GPIO_MODE_AF, 0, 1, GPIO_PULL_NONE, 7, 1};
    const ik_pin rx = {PERIPH_GPIOA, 3, GPIO_MODE_AF, 0, 1, GPIO_PULL_NONE, 7, 0}; /* the nRF52 drives it */
    pin_config(&tx);
    pin_config(&rx);
    NVIC_IPR(IRQ_USART2) = 0x80; /* below USB (0x40) and the PS/2 clock (0x00), above SysTick (0xF0) */
    NVIC_ICPR(IRQ_USART2 >> 5) = 1u << (IRQ_USART2 & 31u);
    NVIC_ISER(IRQ_USART2 >> 5) = 1u << (IRQ_USART2 & 31u);
}

void bt_hw_poll(ik_bt *bt, uint64_t now)
{
    static uint32_t errors_seen;
    while (rx_tail != rx_head) {
        uint8_t b = rx_ring[rx_tail];
        rx_tail = (rx_tail + 1u) % RING;
        ik_bt_rx(bt, b, now);
    }
    uint32_t e = hw_errors;
    while (errors_seen != e) {
        errors_seen++;
        ik_bt_rx_error(bt);
    }
}

/* QEMU build only: USART1 console (see qemu.h). */
#include "qemu.h"

#include "regs.h"

#define USART1_BASE 0x40013800u
#define U_CR1 REG32(USART1_BASE + 0x00u)
#define U_BRR REG32(USART1_BASE + 0x0Cu)
#define U_ISR REG32(USART1_BASE + 0x1Cu)
#define U_RDR REG32(USART1_BASE + 0x24u)
#define U_TDR REG32(USART1_BASE + 0x28u)
#define RCC_APB2ENR REG32(PERIPH_RCC + 0x60u)
#define ISR_RXNE (1u << 5)
#define ISR_TXE (1u << 7)

void qemu_uart_init(void)
{
    RCC_APB2ENR |= 1u << 14; /* USART1EN */
    (void)RCC_APB2ENR;
    U_BRR = 16000000u / 115200u;
    U_CR1 = (1u << 3) | (1u << 2) | 1u; /* TE, RE, UE */
}

void qemu_uart_tx(uint8_t b)
{
    for (unsigned i = 0; i < 100000u && !(U_ISR & ISR_TXE); i++)
        ;
    U_TDR = b;
}

int qemu_uart_rx_ready(void) { return (U_ISR & ISR_RXNE) != 0; }
uint8_t qemu_uart_rx(void) { return (uint8_t)U_RDR; }

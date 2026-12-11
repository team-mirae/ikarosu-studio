/* QEMU build only (make QEMU=1, tests/qemu): never on hardware. USART1 is QEMU's serial0 on b-l475e-iot01a; it
 * carries the console in place of USB CDC. */
#ifndef IK_QEMU_H
#define IK_QEMU_H
#include <stdint.h>

#define IK_QEMU_EEPROM_ADDR 0x20010000u /* the simulated EEPROM's 32 KiB, loaded by QEMU (SRAM1 above our RAM) */

void qemu_uart_init(void);
void qemu_uart_tx(uint8_t b);
int qemu_uart_rx_ready(void);
uint8_t qemu_uart_rx(void);
#endif

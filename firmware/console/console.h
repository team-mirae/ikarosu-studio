/* Diagnostic serial console: docs/spec/console.md. Portable: no hardware access except through port.h. */
#ifndef IK_CONSOLE_H
#define IK_CONSOLE_H

#include <stddef.h>
#include <stdint.h>

#define IK_CONSOLE_LINE_MAX 96u

void console_init(void);

/* Feeds one received byte through the line discipline; runs the command when a line ends. */
void console_rx(uint8_t byte);

/* Executes one complete line (no terminator). Exposed for tests. */
void console_exec(const char *line, size_t n);

/* I2C lease state (i2c.md "Lease"). */
uint64_t console_lease_remaining_ms(void);

#endif

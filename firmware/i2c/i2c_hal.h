/* Pin and time layer under the I2C master (docs/spec/i2c.md). The firmware implements it on PB9/PB8
 * (i2c_hal_stm32.c); host tests implement it with a simulated bus. Lines are open-drain only: "1" releases a
 * line, "0" drives it low; nothing here can drive a line high. */
#ifndef IK_I2C_HAL_H
#define IK_I2C_HAL_H

#include <stdint.h>

void i2c_hal_idle_check_begin(void); /* both lines: input with internal pull-down */
void i2c_hal_release_both(void);     /* both lines: input, no pull (released) */
void i2c_hal_reset_state(void);      /* both lines back to their reset state (analog, no pull) */
void i2c_hal_sda(int level);
void i2c_hal_scl(int level);
int i2c_hal_sda_read(void);
int i2c_hal_scl_read(void);
void i2c_hal_delay_us(uint32_t us);
uint64_t i2c_hal_now_ms(void);
void i2c_hal_poll(void); /* keeps the system alive during long waits (watchdog feed, USB) */

#endif

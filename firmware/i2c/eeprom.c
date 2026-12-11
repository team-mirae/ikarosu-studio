#include "eeprom.h"

#include "i2c.h"
#include "i2c_hal.h"
#include "../keyboard/storage.h" /* ee_read, ee_write */

#define T_READ(n) (1211u + 2u * (n))  /* same budget as AT+EEREAD */
#define T_WRITE 1300u                 /* idle check, 19 bytes, recovery margin */
#define T_PROBE 1100u

static ik_ee_status stop_reason; /* IK_EE_OK = writes allowed */

bool ik_ee_stopped(void) { return stop_reason != IK_EE_OK; }
ik_ee_status ik_ee_stop_reason(void) { return stop_reason; }
void ik_ee_reset(void) { stop_reason = IK_EE_OK; }

const char *ik_ee_status_text(ik_ee_status st)
{
    switch (st) {
    case IK_EE_OK: return "ok";
    case IK_EE_REFUSED: return "outside the writable area";
    case IK_EE_STOPPED: return "writes stopped";
    case IK_EE_BUSY: return "bus busy";
    case IK_EE_BUS: return "bus error";
    case IK_EE_PROTECTED: return "write protected";
    case IK_EE_CYCLE: return "write cycle timeout";
    case IK_EE_VERIFY: return "verify failed";
    case IK_EE_PRESENCE: return "presence required";
    }
    return "?";
}

int ik_ee_read(uint16_t off, uint8_t *buf, unsigned n)
{
    if (n == 0 || n > 32u)
        return -1;
    const uint8_t sel[2] = {(uint8_t)(off >> 8), (uint8_t)off};
    return ik_i2c_select_read(IK_EE_DEVICE, sel, 2, buf, n, T_READ(n)) == IK_I2C_OK ? 0 : -1;
}

static ik_ee_status fail(ik_ee_status st)
{
    ik_ee_wp_low(0);
    stop_reason = st;
    return st;
}

ik_ee_status ik_ee_write(uint16_t off, const uint8_t *data, unsigned n)
{
    uint32_t first = off, end = (uint32_t)off + n;
    if (n == 0 || n > IK_EE_CHUNK || first < IK_EE_WRITABLE_FIRST || end > IK_EE_WRITABLE_END ||
        first / IK_EE_CHUNK != (end - 1u) / IK_EE_CHUNK)
        return IK_EE_REFUSED;
    if (stop_reason != IK_EE_OK)
        return IK_EE_STOPPED;
    if (ik_i2c_in_use())
        return IK_EE_BUSY;

    const uint8_t sel[2] = {(uint8_t)(off >> 8), (uint8_t)off};
    ik_ee_wp_low(1);
    i2c_hal_delay_us(10);
    ik_i2c_status st = ik_i2c_write(IK_EE_DEVICE, sel, 2, data, n, T_WRITE);
    if (st == IK_I2C_DATA_NACK)
        return fail(IK_EE_PROTECTED);
    if (st != IK_I2C_OK)
        return fail(IK_EE_BUS);

    /* ACK polling (datasheet 5.1.4): the part ignores its address until the write cycle ends. WP stays low until
     * then. */
    uint64_t t0 = i2c_hal_now_ms();
    for (;;) {
        st = ik_i2c_probe(IK_EE_DEVICE, T_PROBE);
        if (st == IK_I2C_OK)
            break;
        if (st != IK_I2C_NACK)
            return fail(IK_EE_BUS);
        if (i2c_hal_now_ms() - t0 > IK_EE_CYCLE_MS)
            return fail(IK_EE_CYCLE);
    }
    ik_ee_wp_low(0);

    uint8_t back[IK_EE_CHUNK];
    if (ik_ee_read(off, back, n) != 0)
        return fail(IK_EE_BUS);
    for (unsigned i = 0; i < n; i++)
        if (back[i] != data[i])
            return fail(IK_EE_VERIFY);
    i2c_hal_poll(); /* between chunks, outside any transfer: USB and the watchdog during a long save */
    return IK_EE_OK;
}

/* storage.c's system interface */
int ee_read(uint16_t addr, uint8_t *buf, unsigned n) { return ik_ee_read(addr, buf, n); }
int ee_write(uint16_t addr, const uint8_t *buf, unsigned n) { return ik_ee_write(addr, buf, n) == IK_EE_OK ? 0 : -1; }

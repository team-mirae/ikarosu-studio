/* QEMU build only (never on hardware): the pin layer of i2c_hal.h with a bit-level model of the 24C256 EEPROM at
 * 0x54 behind it, so the real I2C master (i2c.c) and EEPROM code run unchanged. The EEPROM's 32 KiB sit at
 * IK_QEMU_EEPROM_ADDR, loaded by QEMU from a dump (tests/qemu); writes change only that RAM copy and take effect
 * at once (no write cycle, no write protect). Nothing else answers on the bus. */
#include "i2c_hal.h"

#include "../platform/platform.h"
#include "../platform/qemu.h"

#define EE_ADDR 0x54u
#define EE ((volatile uint8_t *)IK_QEMU_EEPROM_ADDR)

void port_poll(void);

enum { IDLE, ADDR, WRITE, READ };
static int m_sda = 1, m_scl = 1; /* what the master leaves the lines at (1 = released) */
static int s_sda_low;            /* the EEPROM pulls SDA low */
static int state, bitcnt, ack_phase, addr_phase, master_nack, nsel;
static uint8_t shift, out;
static uint16_t ptr;
static uint8_t page[64];
static uint64_t page_mask;
static uint16_t page_base;

static int sda_line(void) { return m_sda && !s_sda_low; }

static void commit(void)
{
    for (unsigned i = 0; i < 64; i++)
        if (page_mask & (1ull << i))
            EE[page_base + i] = page[i];
    page_mask = 0;
}

static void load_out(void)
{
    out = EE[ptr];
    ptr = (uint16_t)((ptr + 1u) & 0x7FFFu);
}

static void byte_done(void) /* 8 bits in, start of the ack clock */
{
    if (state == ADDR) {
        if ((shift >> 1) != EE_ADDR) {
            state = IDLE;
            return;
        }
        state = (shift & 1u) ? READ : WRITE;
        nsel = 0;
        addr_phase = 1;
        s_sda_low = 1;
        if (state == READ)
            load_out();
    } else if (state == WRITE) {
        if (nsel < 2) {
            ptr = (uint16_t)(nsel == 0 ? (unsigned)(shift & 0x7Fu) << 8 : (ptr | shift));
            nsel++;
            if (nsel == 2)
                page_base = ptr & 0x7FC0u;
        } else {
            page[ptr & 63u] = shift;
            page_mask |= 1ull << (ptr & 63u);
            ptr = (uint16_t)((ptr & 0x7FC0u) | ((ptr + 1u) & 63u));
        }
        s_sda_low = 1;
    } else { /* READ: release for the master's ack */
        s_sda_low = 0;
    }
    ack_phase = 1;
}

static void scl_rise(void)
{
    if (state == IDLE)
        return;
    if (ack_phase) {
        if (state == READ)
            master_nack = sda_line();
        return;
    }
    if (bitcnt < 8) {
        if (state != READ)
            shift = (uint8_t)((shift << 1) | (unsigned)m_sda);
        bitcnt++;
    }
}

static void scl_fall(void)
{
    if (state == IDLE)
        return;
    if (ack_phase) {
        ack_phase = 0;
        bitcnt = 0;
        s_sda_low = 0;
        int addr_ack = addr_phase;
        addr_phase = 0;
        if (state == READ) {
            if (master_nack) {
                state = IDLE;
                return;
            }
            if (!addr_ack)
                load_out(); /* the byte after the address was loaded with it */
            s_sda_low = !(out & 0x80u);
        }
        return;
    }
    if (bitcnt == 8) {
        byte_done();
        return;
    }
    if (state == READ)
        s_sda_low = !(out & (0x80u >> bitcnt));
}

void i2c_hal_sda(int level)
{
    int before = sda_line();
    m_sda = level ? 1 : 0;
    int after = sda_line();
    if (!m_scl || before == after)
        return;
    if (!after) { /* START (or repeated START) */
        if (state == WRITE && page_mask)
            commit();
        state = ADDR;
        bitcnt = 0;
        ack_phase = 0;
        addr_phase = 0;
        s_sda_low = 0;
    } else { /* STOP */
        if (state == WRITE && page_mask)
            commit();
        state = IDLE;
        s_sda_low = 0;
    }
}

void i2c_hal_scl(int level)
{
    int was = m_scl;
    m_scl = level ? 1 : 0;
    if (!was && m_scl)
        scl_rise();
    else if (was && !m_scl)
        scl_fall();
}

int i2c_hal_sda_read(void) { return sda_line(); }
int i2c_hal_scl_read(void) { return m_scl; }
void i2c_hal_idle_check_begin(void) {}
void i2c_hal_release_both(void)
{
    i2c_hal_scl(1);
    i2c_hal_sda(1);
}
void i2c_hal_reset_state(void) { i2c_hal_release_both(); }
void i2c_hal_delay_us(uint32_t us) { platform_delay_us(us); }
uint64_t i2c_hal_now_ms(void) { return platform_now_ms(); }
void i2c_hal_poll(void) { port_poll(); }

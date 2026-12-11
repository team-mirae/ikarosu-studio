#include "i2c.h"
#include "i2c_hal.h"

/*
 * Every transfer runs inside one context. Two ways out besides success:
 *  - a stretch that outlasts 1 s: the bus is held, so release both lines and stop clocking at once
 *    (`dead`); never clock against a held SCL;
 *  - the command's time budget T_op is spent: run recovery (clock out a stuck slave, STOP) and fail.
 * Either way the pins end in their reset state.
 */
typedef struct {
    uint64_t deadline;
    int dead; /* SCL held past the stretch limit */
} xfer;

static void half(void) { i2c_hal_delay_us(IK_I2C_HALF_US); }

/* Set from acquire() to finish(): a wait inside a transfer may run system code (i2c_hal_poll) that must not start
 * a second transfer on the same pins. */
static int in_xfer;

int ik_i2c_in_use(void) { return in_xfer; }

/* Release SCL and wait for it to read high, up to the stretch limit. */
static int scl_up(xfer *x)
{
    if (x->dead)
        return -1;
    i2c_hal_scl(1);
    if (i2c_hal_scl_read())
        return 0;
    uint64_t t0 = i2c_hal_now_ms();
    while (!i2c_hal_scl_read()) {
        if (i2c_hal_now_ms() - t0 > IK_I2C_STRETCH_MS) {
            if (i2c_hal_scl_read())
                break;
            x->dead = 1;
            i2c_hal_release_both();
            return -1;
        }
        i2c_hal_poll();
    }
    return 0;
}

static int write_bit(xfer *x, int b)
{
    i2c_hal_sda(b);
    half();
    if (scl_up(x))
        return -1;
    half();
    i2c_hal_scl(0);
    return 0;
}

static int read_bit(xfer *x, int *b)
{
    i2c_hal_sda(1);
    half();
    if (scl_up(x))
        return -1;
    i2c_hal_delay_us(IK_I2C_HALF_US / 2u);
    *b = i2c_hal_sda_read();
    i2c_hal_delay_us(IK_I2C_HALF_US - IK_I2C_HALF_US / 2u);
    i2c_hal_scl(0);
    return 0;
}

/* Both lines released and high on entry. */
static void start(void)
{
    i2c_hal_sda(0);
    half();
    i2c_hal_scl(0);
    half();
}

/* SCL low on entry. */
static int repeated_start(xfer *x)
{
    i2c_hal_sda(1);
    half();
    if (scl_up(x))
        return -1;
    half();
    start();
    return 0;
}

/* SCL low on entry. */
static int stop(xfer *x)
{
    i2c_hal_sda(0);
    half();
    if (scl_up(x))
        return -1;
    half();
    i2c_hal_sda(1);
    half();
    return 0;
}

/* Returns 1 if acknowledged, 0 if not, -1 on a dead bus. */
static int write_byte(xfer *x, uint8_t v)
{
    for (int i = 7; i >= 0; i--)
        if (write_bit(x, (v >> i) & 1))
            return -1;
    int nack;
    if (read_bit(x, &nack))
        return -1;
    return nack ? 0 : 1;
}

static int read_byte(xfer *x, uint8_t *v, int ack)
{
    int b;
    uint8_t r = 0;
    for (int i = 0; i < 8; i++) {
        if (read_bit(x, &b))
            return -1;
        r = (uint8_t)(r << 1 | (b & 1));
    }
    *v = r;
    return write_bit(x, ack ? 0 : 1);
}

static int overrun(const xfer *x) { return i2c_hal_now_ms() > x->deadline; }

/* i2c.md "Recovery": release SDA, wait for SCL, up to 9 clocks while SDA is low, then STOP if SDA is high. */
static void recover(xfer *x)
{
    i2c_hal_sda(1);
    if (scl_up(x))
        return;
    for (int i = 0; i < 9 && !i2c_hal_sda_read(); i++) {
        i2c_hal_scl(0);
        half();
        if (scl_up(x))
            return;
        half();
    }
    if (!i2c_hal_sda_read())
        return;
    i2c_hal_scl(0);
    half();
    stop(x);
}

/* Idle check: pull-downs on, 2 ms, both must read high; then released. */
static ik_i2c_status acquire(xfer *x, uint32_t t_op_ms)
{
    if (in_xfer)
        return IK_I2C_BUSY; /* pins untouched */
    in_xfer = 1;
    x->dead = 0;
    x->deadline = i2c_hal_now_ms() + t_op_ms;
    i2c_hal_idle_check_begin();
    i2c_hal_delay_us(2000);
    int ok = i2c_hal_sda_read() && i2c_hal_scl_read();
    if (!ok) {
        i2c_hal_reset_state();
        in_xfer = 0;
        return IK_I2C_NOT_IDLE;
    }
    i2c_hal_release_both();
    return IK_I2C_OK;
}

static ik_i2c_status finish(xfer *x, ik_i2c_status st)
{
    if (st == IK_I2C_TIMEOUT && !x->dead)
        recover(x);
    if (x->dead)
        st = IK_I2C_TIMEOUT;
    i2c_hal_reset_state();
    in_xfer = 0;
    return st;
}

/* Status after a step: dead bus -> TIMEOUT; budget spent -> TIMEOUT (finish() recovers). */
#define STEP(expr)                                                                                                 \
    do {                                                                                                           \
        if ((expr) < 0 || x.dead)                                                                                  \
            return finish(&x, IK_I2C_TIMEOUT);                                                                     \
        if (overrun(&x))                                                                                           \
            return finish(&x, IK_I2C_TIMEOUT);                                                                     \
    } while (0)

/* Address phase; on NACK sends STOP and fails. */
#define ADDRESS(byte)                                                                                              \
    do {                                                                                                           \
        int a_ = write_byte(&x, (byte));                                                                           \
        STEP(a_);                                                                                                  \
        if (a_ == 0) {                                                                                             \
            STEP(stop(&x));                                                                                        \
            return finish(&x, IK_I2C_NACK);                                                                        \
        }                                                                                                          \
    } while (0)

ik_i2c_status ik_i2c_scan(uint32_t t_op_ms, uint8_t *found, unsigned *nfound)
{
    xfer x;
    *nfound = 0;
    ik_i2c_status st = acquire(&x, t_op_ms);
    if (st)
        return st;
    for (unsigned a = IK_I2C_SCAN_FIRST; a <= IK_I2C_SCAN_LAST; a++) {
        start();
        int ack = write_byte(&x, (uint8_t)(a << 1));
        STEP(ack);
        STEP(stop(&x));
        if (ack == 1)
            found[(*nfound)++] = (uint8_t)a;
    }
    return finish(&x, IK_I2C_OK);
}

static ik_i2c_status read_phase(xfer *xp, uint8_t *buf, unsigned n)
{
    xfer x = *xp;
    for (unsigned i = 0; i < n; i++) {
        int r = read_byte(&x, &buf[i], i + 1 < n);
        *xp = x;
        if (r < 0 || x.dead || overrun(&x))
            return IK_I2C_TIMEOUT;
    }
    int r = stop(&x);
    *xp = x;
    if (r < 0 || x.dead)
        return IK_I2C_TIMEOUT;
    return IK_I2C_OK;
}

ik_i2c_status ik_i2c_read(uint8_t addr, uint8_t *buf, unsigned n, uint32_t t_op_ms)
{
    xfer x;
    ik_i2c_status st = acquire(&x, t_op_ms);
    if (st)
        return st;
    start();
    ADDRESS((uint8_t)(addr << 1 | 1u));
    return finish(&x, read_phase(&x, buf, n));
}

ik_i2c_status ik_i2c_select_read(uint8_t addr, const uint8_t *sel, unsigned nsel, uint8_t *buf, unsigned n,
                                 uint32_t t_op_ms)
{
    xfer x;
    ik_i2c_status st = acquire(&x, t_op_ms);
    if (st)
        return st;
    start();
    ADDRESS((uint8_t)(addr << 1));
    for (unsigned i = 0; i < nsel; i++)
        ADDRESS(sel[i]); /* a NACKed select byte also ends in STOP and "no ack" */
    STEP(repeated_start(&x));
    ADDRESS((uint8_t)(addr << 1 | 1u));
    return finish(&x, read_phase(&x, buf, n));
}

ik_i2c_status ik_i2c_write(uint8_t addr, const uint8_t *sel, unsigned nsel, const uint8_t *data, unsigned n,
                           uint32_t t_op_ms)
{
    xfer x;
    ik_i2c_status st = acquire(&x, t_op_ms);
    if (st)
        return st;
    start();
    ADDRESS((uint8_t)(addr << 1));
    for (unsigned i = 0; i < nsel; i++)
        ADDRESS(sel[i]);
    for (unsigned i = 0; i < n; i++) {
        int a = write_byte(&x, data[i]);
        STEP(a);
        if (a == 0) { /* write protect: nothing is written; STOP ends the transfer */
            STEP(stop(&x));
            return finish(&x, IK_I2C_DATA_NACK);
        }
    }
    STEP(stop(&x)); /* right after the last ACK: starts the write cycle */
    return finish(&x, IK_I2C_OK);
}

ik_i2c_status ik_i2c_probe(uint8_t addr, uint32_t t_op_ms)
{
    xfer x;
    ik_i2c_status st = acquire(&x, t_op_ms);
    if (st)
        return st;
    start();
    ADDRESS((uint8_t)(addr << 1));
    STEP(stop(&x));
    return finish(&x, IK_I2C_OK);
}

/* Host simulation of the system under the console: time, output capture, memory, and a bit-level I2C bus with
 * device models. Implements firmware/console/port.h and firmware/i2c/i2c_hal.h. */
#ifndef IK_SIM_H
#define IK_SIM_H

#include <stddef.h>
#include <stdint.h>

#include "../firmware/console/port.h"

/* ---- time ---- */
extern uint64_t sim_us;

/* ---- console output ---- */
#define SIM_MAX_LINES 10000
extern char *sim_lines[SIM_MAX_LINES];
extern int sim_nlines;
extern int sim_host_reading;  /* 0: every write times out */
extern int sim_last_action;   /* 1 enter updater, 2 restart, 10+n failtest n */
void sim_clear_output(void);
extern uint16_t sim_matrix[7]; /* what port_matrix reports */
/* Feeds a whole input string (bytes as given) into console_rx. */
void sim_type(const char *s);

/* ---- memory: unset bytes read as 0xEE ---- */
void sim_mem_set(uint32_t addr, const uint8_t *data, size_t n);
void sim_mem_clear(void);

/* ---- I2C bus ---- */
typedef enum { DEV_EEPROM, DEV_IDPAGE, DEV_PAD } sim_dev_kind;

typedef struct {
    sim_dev_kind kind;
    uint8_t addr;
    int present;
    uint32_t stretch_ms;     /* holds SCL low this long after its address byte; 0 = never */
    int hold_forever;        /* holds SCL low after its address byte until power is removed */
    /* state */
    int state, bit, rw, master_ack, hold_scl, sda_low;
    uint8_t shift;
    uint64_t hold_until_us;
    unsigned nselect;        /* select bytes received in this transaction */
    uint8_t sel[2];
    unsigned data_writes;    /* data bytes beyond the selects (must stay 0 except on the EEPROM's writable area) */
    /* EEPROM write model (WB24C256 datasheet): data bytes go to a 64-byte page buffer, wrapping inside the page;
     * a STOP right after an acknowledged data byte commits them and starts a write cycle, during which the device
     * acknowledges nothing; with WP high, data bytes are NACKed and nothing is written. */
    uint8_t page[64];
    uint64_t page_mask;
    uint16_t page_base;
    uint64_t busy_until_us;
    unsigned commits;
    uint16_t ptr;            /* EEPROM pointer, pad offset */
    uint16_t last_written;   /* pad: offset of the last register select */
    uint8_t mem[32768];
} sim_dev;

#define SIM_NDEV 6
extern sim_dev sim_devs[SIM_NDEV];
void sim_bus_reset(void);
extern int sim_wp_driven_low;   /* PB7 driven low by the firmware */
extern int sim_wp_idle_high;    /* the board pulls WP high when PB7 is not driven (datasheet: internal pull-down) */
extern uint32_t sim_twr_us;     /* write cycle, default 3000 */
extern int sim_ee_corrupt_at;
extern void (*sim_poll_hook)(void); /* run by i2c_hal_poll (the system code a wait inside a transfer runs) */   /* EEPROM offset whose committed byte is inverted (a bad cell); -1 none */   /* the JIS bus: pads 0x08-0x0B, EEPROM 0x54, ID page 0x5C, nothing stretching */
sim_dev *sim_dev_at(uint8_t addr);

/* Electrical record */
extern int sim_pin_mode;            /* 0 reset state (analog), 1 idle-check pull-downs, 2 released/driven */
extern int sim_master_sda, sim_master_scl; /* 1 released, 0 driven low */
extern int sim_external_pullups;    /* 0: lines float low under the internal pull-downs */
extern unsigned long sim_scl_edges;
extern uint64_t sim_min_low_us, sim_min_high_us; /* shortest SCL phases seen */
extern int sim_reads_in_analog;     /* reads while in analog mode (always 0 per i2c.md) */
void sim_phase_stats_reset(void);

#endif

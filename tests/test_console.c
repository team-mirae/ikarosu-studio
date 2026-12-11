/* Test vectors of docs/spec/console.md, i2c.md and eeprom.md, run against the portable console and I2C master on
 * a simulated bus (tests/sim.c). */
#include "../firmware/console/console.h"
#include "check.h"
#include "sim.h"

#include <stdlib.h>

/* Runs one command line (CR-terminated) and compares the reply lines with want[] (NULL-terminated). */
static void expect(const char *in, const char *const *want)
{
    sim_clear_output();
    sim_type(in);
    int n = 0;
    while (want[n])
        n++;
    ik_checks++;
    int bad = sim_nlines != n;
    for (int i = 0; !bad && i < n; i++)
        bad = strcmp(sim_lines[i], want[i]) != 0;
    if (bad) {
        ik_failures++;
        fprintf(stderr, "transcript mismatch for %s", in);
        fprintf(stderr, "\n  got:\n");
        for (int i = 0; i < sim_nlines; i++)
            fprintf(stderr, "    %s\n", sim_lines[i]);
        fprintf(stderr, "  want:\n");
        for (int i = 0; i < n; i++)
            fprintf(stderr, "    %s\n", want[i]);
    }
}
#define EXPECT(in, ...) expect(in, (const char *const[]){__VA_ARGS__, NULL})

static void console_vectors(void)
{
    const uint8_t vec[8] = {0xe0, 0x91, 0x00, 0x20, 0xa1, 0x01, 0x00, 0x08};
    uint8_t ff[32];
    memset(ff, 0xff, sizeof ff);
    sim_mem_set(0x08000000, vec, 8);
    sim_mem_set(0x08006000, ff, 32);

    EXPECT("AT\r", "OK");
    EXPECT("at+dump=08000000,8\r", "+DUMP: 08000000 e0910020a1010008", "+CRC: crc32=944234e1 len=8", "OK");
    EXPECT("AT+DUMP=08006000,20\r", "+DUMP: 08006000 ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff",
           "+CRC: crc32=ff6cab0b len=20", "OK");
    EXPECT("AT+DUMP=0,10\r", "ERROR: outside flash, system memory and RAM");
    EXPECT("AT+FOO\r", "ERROR: unknown command");
    EXPECT("hello\r", "ERROR: not an AT command");
}

static void console_edges(void)
{
    EXPECT("at+info\r", "+INFO: version=0.1.0+test", "+INFO: uid=a0a1a2a3a4a5a6a7a8a9aaab", "+INFO: flash_kib=256",
           "+INFO: vtor=08008400", "+INFO: rcc_csr=14000602", "+INFO: own_watchdog=false", "+INFO: optr=fffff8bb",
           "+INFO: rdp=1", "+INFO: pcrop1sr=ffffffff", "+INFO: pcrop1er=00000000", "+INFO: wrp1ar=000000ff",
           "+INFO: wrp1br=000000ff", "+INFO: handoff_a=aedeaede", "+INFO: handoff_b=00000000",
           "+INFO: app_record=482e8b009e4f01000224000000000000", "OK");
    sim_clear_output();
    sim_type("At+Info\r");
    CHECK(sim_nlines == 16 && strcmp(sim_lines[15], "OK") == 0);

    EXPECT("AT+\r", "ERROR: unknown command");
    EXPECT("AT+DUMP=0803FFF0,20\r", "ERROR: outside flash, system memory and RAM");
    sim_clear_output();
    sim_type("AT+DUMP=0803FFF0,10\r");
    CHECK_EQ_U(sim_nlines, 3);
    CHECK(sim_nlines == 3 && strlen(sim_lines[0]) == strlen("+DUMP: 0803fff0 ") + 32);
    EXPECT("AT+DUMP=08000000,0\r", "ERROR: outside flash, system memory and RAM");
    EXPECT("AT+DUMP=FFFFFFFF,2\r", "ERROR: outside flash, system memory and RAM"); /* overflow */
    EXPECT("AT+DUMP=1FFF7800,10\r", "+DUMP: 1fff7800 eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee", "+CRC: crc32=bbc1ba17 len=10",
           "OK");
    EXPECT("AT+DUMP=1FFF7800,11\r", "ERROR: outside flash, system memory and RAM");
    EXPECT("AT+DUMP=2000FFF0,10\r", "+DUMP: 2000fff0 eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee", "+CRC: crc32=bbc1ba17 len=10",
           "OK");
    EXPECT("AT+DUMP=0x08000000 , 0X8\r", "+DUMP: 08000000 e0910020a1010008", "+CRC: crc32=944234e1 len=8", "OK");
    EXPECT("AT+DUMP=08000000\r", "ERROR: usage: AT+DUMP=<addr>,<len>");
    EXPECT("AT+DUMP=08000000,\r", "ERROR: usage: AT+DUMP=<addr>,<len>");
    EXPECT("AT+DUMP=0800000g,8\r", "ERROR: usage: AT+DUMP=<addr>,<len>");
    EXPECT("AT+DUMP=1,2,3,4,5,6,7,8,9\r", "ERROR: usage: AT+DUMP=<addr>,<len>");
    EXPECT("AT+INFO=1\r", "ERROR: usage: AT+INFO");
    EXPECT("ATI\r", "ERROR: unknown command");

    /* multi-line dump: 70 bytes -> 32 + 32 + 6, CRC over all */
    sim_clear_output();
    sim_type("AT+DUMP=08000000,46\r");
    CHECK_EQ_U(sim_nlines, 5);
    if (sim_nlines == 5) {
        CHECK(strncmp(sim_lines[1], "+DUMP: 08000020 ", 16) == 0);
        CHECK(strncmp(sim_lines[2], "+DUMP: 08000040 ", 16) == 0 && strlen(sim_lines[2]) == 16 + 12);
        CHECK(strncmp(sim_lines[3], "+CRC: crc32=", 12) == 0 && strstr(sim_lines[3], " len=46"));
    }

    /* line discipline: CR LF is one terminator, empty lines ignored, control bytes dropped */
    sim_clear_output();
    sim_type("AT\r\n\r\n\n");
    CHECK_EQ_U(sim_nlines, 1);
    EXPECT("A\x01T\x7f\r", "OK");
    EXPECT("   \r", NULL);
    /* 96 characters is fine, 97 is too long and not executed */
    char l[200];
    memset(l, ' ', sizeof l);
    memcpy(l, "AT", 2);
    l[96] = '\r';
    l[97] = 0;
    EXPECT(l, "OK");
    l[96] = ' ';
    l[97] = '\r';
    l[98] = 0;
    EXPECT(l, "ERROR: line too long");
    memset(l, 'x', 150);
    strcpy(l + 150, "\nAT\n");
    sim_clear_output();
    sim_type(l);
    CHECK(sim_nlines == 2 && strcmp(sim_lines[0], "ERROR: line too long") == 0 && strcmp(sim_lines[1], "OK") == 0);

    /* host not reading: AT+DUMP aborts after the per-line timeout, no +CRC */
    sim_host_reading = 0;
    uint64_t t0 = sim_us;
    sim_clear_output();
    sim_type("AT+DUMP=08000000,40\r");
    CHECK_EQ_U(sim_nlines, 0);
    CHECK(sim_us - t0 >= 2000000u && sim_us - t0 < 3000000u); /* 2 s line wait + 250 ms error line */
    sim_host_reading = 1;

    EXPECT("AT+BOOT\r", "OK");
    CHECK_EQ_U(sim_last_action, 1);
    EXPECT("AT+RESET\r", "OK");
    CHECK_EQ_U(sim_last_action, 2);
    EXPECT("at+rst\r", "OK");
    CHECK_EQ_U(sim_last_action, 2);
    EXPECT("AT+FAILTEST=hang\r", "OK");
    CHECK_EQ_U(sim_last_action, 10 + FAILTEST_HANG);
    EXPECT("AT+FAILTEST=LOCKUP\r", "OK");
    CHECK_EQ_U(sim_last_action, 10 + FAILTEST_LOCKUP);
    EXPECT("AT+FAILTEST=USB\r", "OK");
    CHECK_EQ_U(sim_last_action, 10 + FAILTEST_USB);
    EXPECT("AT+FAILTEST=FAULT\r", "OK");
    CHECK_EQ_U(sim_last_action, 10 + FAILTEST_FAULT);
    EXPECT("AT+FAILTEST=NOPE\r", "ERROR: usage: AT+FAILTEST=<HANG|FAULT|LOCKUP|USB>");
    CHECK_EQ_U(sim_last_action, 0);

    sim_clear_output();
    sim_type("AT+HELP\r");
    CHECK(sim_nlines > 10 && strcmp(sim_lines[sim_nlines - 1], "OK") == 0);
    for (int i = 0; i + 1 < sim_nlines; i++)
        CHECK(strncmp(sim_lines[i], "+HELP: ", 7) == 0);
}

/* The EEPROM image of eeprom.md's vectors (synthetic except for the bytes the vectors name). */
static void load_eeprom(void)
{
    static const uint16_t layer0[8][15] = {
        {0x0029, 0x001e, 0x001f, 0x0020, 0x0021, 0x0022, 0x0023, 0x0024, 0x0025, 0x0026, 0x0027, 0x002d, 0x002e,
         0x004c, 0x002a},
        {0x002b, 0x0014, 0x001a, 0x0008, 0x0015, 0x0017, 0x001c, 0x0018, 0x000c, 0x0012, 0x0013, 0x002f, 0x0030,
         0x0000, 0x0089},
        {0x00e0, 0x0004, 0x0016, 0x0007, 0x0009, 0x000a, 0x000b, 0x000d, 0x000e, 0x000f, 0x0033, 0x0034, 0x0032,
         0x0000, 0x0028},
        {0x00e1, 0x001d, 0x001b, 0x0006, 0x0019, 0x0005, 0x0011, 0x0010, 0x0036, 0x0037, 0x0038, 0x0087, 0x0052,
         0x00e5, 0x0000},
        {0x5101, 0x0035, 0x00e3, 0x00e2, 0x0091, 0x002c, 0x0090, 0x0088, 0x0000, 0x00e6, 0x5103, 0x0050, 0x0051,
         0x004f, 0x0000},
        {0, 0, 0, 0, 0x00f4, 0x5102, 0x00f6, 0, 0, 0, 0, 0x0052, 0x0051, 0, 0},
        {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x0050, 0x004f, 0, 0},
        {0, 0, 0, 0x00fb, 0x00fc, 0, 0, 0, 0, 0, 0, 0x00f9, 0x00fa, 0, 0},
    };
    sim_dev *e = sim_dev_at(0x54);
    memset(e->mem, 0, sizeof e->mem);
    e->mem[0] = 0xe9, e->mem[1] = 0xfe, e->mem[7] = 0xff;
    for (int r = 0; r < 8; r++)
        for (int c = 0; c < 15; c++) {
            unsigned o = 0x36 + (unsigned)(r * 15 + c) * 2;
            e->mem[o] = (uint8_t)(layer0[r][c] >> 8);
            e->mem[o + 1] = (uint8_t)layer0[r][c];
        }
    e->mem[0x126] = 0x00, e->mem[0x127] = 0xa5, e->mem[0x128] = 0x00, e->mem[0x129] = 0x3a;
    for (unsigned b = 0; b < 4; b++)
        e->mem[b * 0xF00 + 0x23] = 0x25, e->mem[b * 0xF00 + 0x24] = 0x12, e->mem[b * 0xF00 + 0x25] = 0x05;
    memset(e->mem + 0x7FC8, 0xff, 0x8000 - 0x7FC8);
}

static unsigned total_data_writes(void)
{
    unsigned n = 0;
    for (int i = 0; i < SIM_NDEV; i++)
        n += sim_devs[i].data_writes;
    return n;
}

static void i2c_vectors(void)
{
    sim_bus_reset();
    load_eeprom();
    console_init();

    /* 2: no lease, pins untouched */
    sim_phase_stats_reset();
    EXPECT("AT+SCAN=PB9,PB8\r", "ERROR: no I2C lease");
    CHECK_EQ_U(sim_scl_edges, 0);
    CHECK_EQ_U(sim_pin_mode, 0);

    /* 3: lease shorter than T_op */
    EXPECT("AT+I2CLEASE=1000\r", "+LEASE: granted_ms=1000", "OK");
    EXPECT("AT+SCAN=PB9,PB8\r", "+LEASE: need_ms=5050 have_ms=1000", "ERROR: lease too short");
    /* 4 */
    EXPECT("AT+I2CLEASE=0\r", "+LEASE: granted_ms=0", "OK");
    EXPECT("AT+SCAN=PB9,PB8\r", "ERROR: no I2C lease");
    /* 5 */
    EXPECT("AT+SCAN=PB7,PB8\r", "ERROR: only PB9,PB8");
    EXPECT("at+scan=pb9, pb8\r", "ERROR: no I2C lease"); /* case-insensitive pins, spaces ignored */

    /* 1: scan of the JIS bus */
    EXPECT("AT+I2CLEASE=600000\r", "+LEASE: granted_ms=600000", "OK");
    sim_phase_stats_reset();
    EXPECT("AT+SCAN=PB9,PB8\r", "+I2C: addr=0x08", "+I2C: addr=0x09", "+I2C: addr=0x0a", "+I2C: addr=0x0b",
           "+I2C: addr=0x54", "+I2C: addr=0x5c", "+SCAN: count=6", "OK");
    CHECK(sim_min_low_us >= 5 && sim_min_high_us >= 5); /* every SCL phase at least 5 us */
    CHECK_EQ_U(sim_pin_mode, 0);                         /* pins back in reset state */
    CHECK_EQ_U(sim_reads_in_analog, 0);

    /* 6, 7 (unverified on hardware; the simulated pad follows i2c.md) */
    EXPECT("AT+WRRD=PB9,PB8,0b,06,1\r", "+DATA: addr=0x0b reg=0x06 data=42", "OK");
    EXPECT("AT+WRRD=PB9,PB8,0b,20,1\r", "ERROR: no ack");
    /* AT+READ of a pad reads from its last written offset */
    EXPECT("AT+READ=PB9,PB8,0b,2\r", "+DATA: addr=0x0b data=42b7", "OK");
    EXPECT("AT+READ=PB9,PB8,0b,1\r", "+DATA: addr=0x0b data=42", "OK");
    EXPECT("AT+READ=PB9,PB8,30,1\r", "ERROR: no ack");
    EXPECT("AT+WRRD=PB9,PB8,30,0,1\r", "ERROR: no ack");
    EXPECT("AT+READ=PB9,PB8,80,1\r", "ERROR: usage: AT+READ=PB9,PB8,<addr>,<n>");
    EXPECT("AT+READ=PB9,PB8,0b,0\r", "ERROR: usage: AT+READ=PB9,PB8,<addr>,<n>");
    EXPECT("AT+READ=PB9,PB8,0b,21\r", "ERROR: usage: AT+READ=PB9,PB8,<addr>,<n>");
    EXPECT("AT+WRRD=PB9,PB8,0b,100,1\r", "ERROR: usage: AT+WRRD=PB9,PB8,<addr>,<reg>,<n>");
    sim_clear_output();
    sim_type("AT+READ=PB9,PB8,0b,20\r");
    CHECK(sim_nlines == 2 && strlen(sim_lines[0]) == strlen("+DATA: addr=0x0b data=") + 64);
    /* bytes past a pad's 32-byte buffer read 0xFF */
    EXPECT("AT+WRRD=PB9,PB8,08,1f,2\r", "+DATA: addr=0x08 reg=0x1f data=9fff", "OK");
    CHECK_EQ_U(total_data_writes(), 0);
}

static void eeprom_vectors(void)
{
    EXPECT("AT+EEREAD=PB9,PB8,54,0,10\r", "+EE: addr=0x54 off=0x0000 data=e9fe0000000000ff0000000000000000", "OK");
    EXPECT("AT+EEREAD=PB9,PB8,54,36,20\r",
           "+EE: addr=0x54 off=0x0036 data=0029001e001f00200021002200230024002500260027002d002e004c002a002b", "OK");
    EXPECT("AT+EEREAD=PB9,PB8,54,126,4\r", "+EE: addr=0x54 off=0x0126 data=00a5003a", "OK");
    EXPECT("AT+EEREAD=PB9,PB8,54,f20,8\r", "+EE: addr=0x54 off=0x0f20 data=0000002512050000", "OK");
    EXPECT("AT+EEREAD=PB9,PB8,54,7fe0,20\r",
           "+EE: addr=0x54 off=0x7fe0 data=ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff", "OK");
    EXPECT("AT+EEREAD=PB9,PB8,54,8000,10\r", "+EE: addr=0x54 off=0x8000 data=e9fe0000000000ff0000000000000000", "OK");
    EXPECT("AT+EEREAD=PB9,PB8,54,10000,1\r", "ERROR: usage: AT+EEREAD=PB9,PB8,<addr>,<off>,<n>");
    EXPECT("AT+EEREAD=PB9,PB8,54,0,21\r", "ERROR: usage: AT+EEREAD=PB9,PB8,<addr>,<off>,<n>");
    /* the identification page is readable */
    sim_clear_output();
    sim_type("AT+EEREAD=PB9,PB8,5c,0,4\r");
    CHECK(sim_nlines == 2 && strcmp(sim_lines[1], "OK") == 0);

    /* the layer-0 keymap of block 1, row by row */
    for (int r = 0; r < 8; r++) {
        char cmd[64];
        snprintf(cmd, sizeof cmd, "AT+EEREAD=PB9,PB8,54,%x,1e\r", 0x36 + r * 30);
        sim_clear_output();
        sim_type(cmd);
        CHECK(sim_nlines == 2);
    }
    CHECK_EQ_U(total_data_writes(), 0); /* nothing was ever written */
}

static void stretching(void)
{
    /* a sleeping pad stretching 470 ms on its address byte: still a clean scan */
    sim_bus_reset();
    load_eeprom();
    sim_dev_at(0x0b)->stretch_ms = 470;
    sim_dev_at(0x08)->stretch_ms = 470;
    uint64_t t0 = sim_us;
    EXPECT("AT+SCAN=PB9,PB8\r", "+I2C: addr=0x08", "+I2C: addr=0x09", "+I2C: addr=0x0a", "+I2C: addr=0x0b",
           "+I2C: addr=0x54", "+I2C: addr=0x5c", "+SCAN: count=6", "OK");
    CHECK(sim_us - t0 >= 940000u);

    /* all four pads asleep at 1 s minus a little: still within T_op */
    for (uint8_t a = 0x08; a <= 0x0b; a++)
        sim_dev_at(a)->stretch_ms = 990;
    sim_clear_output();
    sim_type("AT+SCAN=PB9,PB8\r");
    CHECK(sim_nlines == 8 && strcmp(sim_lines[7], "OK") == 0);
    for (uint8_t a = 0x08; a <= 0x0b; a++)
        sim_dev_at(a)->stretch_ms = 0;

    /* a stretch longer than 1 s: bus timeout, no clocking against the held SCL, both lines released */
    sim_dev_at(0x0a)->stretch_ms = 1500;
    t0 = sim_us;
    EXPECT("AT+WRRD=PB9,PB8,0a,06,1\r", "ERROR: bus timeout");
    CHECK(sim_us - t0 >= 1000000u); /* did not give up earlier than 1 s */
    CHECK_EQ_U(sim_pin_mode, 0);
    sim_dev_at(0x0a)->stretch_ms = 0;
    sim_bus_reset();
    load_eeprom();

    /* a pad holding SCL for good: bus timeout, then every command fails the idle check, nothing driven */
    sim_dev_at(0x09)->hold_forever = 1;
    EXPECT("AT+READ=PB9,PB8,09,1\r", "ERROR: bus timeout");
    sim_phase_stats_reset();
    EXPECT("AT+EEREAD=PB9,PB8,54,0,1\r", "ERROR: both lines must idle high");
    CHECK_EQ_U(sim_scl_edges, 0);
    CHECK_EQ_U(sim_pin_mode, 0);
    sim_bus_reset();
    load_eeprom();

    /* no pull-ups (wrong pins or a dead bus): idle check fails */
    sim_external_pullups = 0;
    EXPECT("AT+SCAN=PB9,PB8\r", "ERROR: both lines must idle high");
    sim_external_pullups = 1;
    EXPECT("AT+EEREAD=PB9,PB8,54,126,4\r", "+EE: addr=0x54 off=0x0126 data=00a5003a", "OK");
    CHECK_EQ_U(total_data_writes(), 0);
}

static void lease_expiry(void)
{
    console_init();
    EXPECT("AT+I2CLEASE=3000\r", "+LEASE: granted_ms=3000", "OK");
    EXPECT("AT+EEREAD=PB9,PB8,54,0,1\r", "+EE: addr=0x54 off=0x0000 data=e9", "OK");
    sim_us += 2000000u; /* 2 s later fewer than 1,213 ms remain */
    sim_clear_output();
    sim_type("AT+EEREAD=PB9,PB8,54,0,1\r");
    CHECK(sim_nlines == 2 && strncmp(sim_lines[0], "+LEASE: need_ms=1213 have_ms=", 29) == 0 &&
          strcmp(sim_lines[1], "ERROR: lease too short") == 0);
    sim_us += 2000000u;
    EXPECT("AT+EEREAD=PB9,PB8,54,0,1\r", "ERROR: no I2C lease");
    /* a new lease replaces the old deadline, shorter or longer */
    EXPECT("AT+I2CLEASE=100000\r", "+LEASE: granted_ms=100000", "OK");
    EXPECT("AT+I2CLEASE=2000\r", "+LEASE: granted_ms=2000", "OK");
    EXPECT("AT+I2CLEASE=1x\r", "ERROR: usage: AT+I2CLEASE=<ms>");
}

int main(void)
{
    sim_bus_reset();
    console_init();
    console_vectors();
    console_edges();
    i2c_vectors();
    eeprom_vectors();
    stretching();
    lease_expiry();
    sim_clear_output();
    TEST_DONE("test_console");
}

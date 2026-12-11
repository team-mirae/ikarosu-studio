/* The console as built into the keyboard firmware: AT+MATRIX present, pad-bus commands absent (console.md: the
 * keyboard firmware limits them until its spec allows them). */
#include "../firmware/console/console.h"
#include "check.h"
#include "sim.h"

static void expect1(const char *in, const char *l0, const char *l1)
{
    sim_clear_output();
    sim_type(in);
    CHECK_EQ_U(sim_nlines, l1 ? 2 : 1);
    if (sim_nlines >= 1)
        CHECK_STR(sim_lines[0], l0);
    if (l1 && sim_nlines >= 2)
        CHECK_STR(sim_lines[1], l1);
}

static void expect3(const char *in, const char *l0, const char *l1, const char *l2)
{
    sim_clear_output();
    sim_type(in);
    CHECK_EQ_U(sim_nlines, 3);
    if (sim_nlines == 3) {
        CHECK_STR(sim_lines[0], l0);
        CHECK_STR(sim_lines[1], l1);
        CHECK_STR(sim_lines[2], l2);
    }
}

int main(void)
{
    console_init();
    sim_matrix[0] = 0x0001;           /* Esc */
    sim_matrix[4] = (1u << 0) | (1u << 10); /* both Fn */
    sim_matrix[6] = 0x0003;           /* DIP SW1, SW2 ON */
    expect1("AT+MATRIX\r", "+MATRIX: r0=0001 r1=0000 r2=0000 r3=0000 r4=0401 r5=0000 r6=0003", "OK");
    expect1("AT+MATRIX=1\r", "ERROR: usage: AT+MATRIX", NULL);
    expect1("AT+SCAN=PB9,PB8\r", "ERROR: unknown command", NULL);
    /* the read-only EEPROM pair is on in the keyboard firmware (dumps); the rest of the bus stays off */
    expect1("AT+EEREAD=PB9,PB8,54,0,1\r", "ERROR: no I2C lease", NULL);
    expect1("AT+I2CLEASE=1000\r", "+LEASE: granted_ms=1000", "OK");
    expect1("AT+READ=PB9,PB8,54,1\r", "ERROR: unknown command", NULL);
    expect1("AT+CONTROLS\r",
            "+CONTROLS: pads=1011 stick=5 accel=1 profile=2 ansi=0 natural_scroll=1 natural_pointing=1", "OK");
    sim_clear_output();
    sim_type("AT+STICKINFO\r");
    CHECK_EQ_U(sim_nlines, 3);
    if (sim_nlines == 3) {
        CHECK_STR(sim_lines[0],
                  "+STICKINFO: state=ready id=00 attempts=0 packets=12 dropped=1 errors=0 interval_ms=10 max_m=44 taps=3");
        CHECK_STR(sim_lines[1], "+STICKINFO: edges=0 bytes=0 fail=- fail_byte=- last_byte=fa send_stage=0 seen=-");
        CHECK_STR(sim_lines[2], "OK");
    }
    expect1("AT+STICKRAW=0\r", "ERROR: usage: AT+STICKRAW=<ms>", NULL);
    sim_clear_output();
    sim_type("AT+STICKRAW=5\r");
    CHECK_EQ_U(sim_nlines, 3);
    if (sim_nlines == 3) {
        CHECK_STR(sim_lines[0], "+STICKRAW: -5,5");
        CHECK_STR(sim_lines[2], "OK");
    }
    expect1("AT+STICKRESET\r", "OK", NULL);
    expect3("AT+STICKTUNE\r", "+STICKTUNE: FS=80 M=1680 DZ=60 FINE=100 EXP=1300 KNEE=700 WIDTH=360",
            "+STICKTUNE: SM=24 HOLD=15 SDZ=60 SFINE=250 SEXP=1000 SKNEE=600 SWIDTH=500", "OK");
    expect3("AT+STICKTUNE=sknee,500\r", "+STICKTUNE: FS=80 M=1680 DZ=60 FINE=100 EXP=1300 KNEE=700 WIDTH=360",
            "+STICKTUNE: SM=24 HOLD=15 SDZ=60 SFINE=250 SEXP=1000 SKNEE=500 SWIDTH=500", "OK");
    expect1("AT+STICKTUNE=FS,5\r", "ERROR: out of range", NULL);
    expect1("AT+STICKTUNE=SPEED,5\r", "ERROR: usage: AT+STICKTUNE[=<name>,<n>|=DEFAULT]", NULL);
    sim_clear_output();
    sim_type("AT+STICKTUNE=DEFAULT\r");
    CHECK_EQ_U(sim_nlines, 3);
    if (sim_nlines == 3)
        CHECK_STR(sim_lines[1], "+STICKTUNE: SM=24 HOLD=15 SDZ=60 SFINE=250 SEXP=1000 SKNEE=600 SWIDTH=500");
    sim_clear_output();
    sim_type("AT+GPIO\r");
    CHECK_EQ_U(sim_nlines, 5);
    if (sim_nlines == 5) {
        CHECK_STR(sim_lines[1], "+GPIO: port=B idr=dfff moder=00000000 pupdr=00000000 otyper=0000 odr=0000");
        CHECK_STR(sim_lines[3], "+GPIO: raw r0=0000 r1=0000 r2=0002 r3=0000 r4=0000 r5=0000 r6=0000");
        CHECK_STR(sim_lines[4], "OK");
    }
    expect1("AT\r", "OK", NULL);
    sim_clear_output();
    TEST_DONE("test_console_kbd");
}

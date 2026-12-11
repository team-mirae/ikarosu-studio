/* Start-up, clocks, time, pins and the two exits (docs/spec/platform.md, failsafe.md). */
#ifndef IK_PLATFORM_H
#define IK_PLATFORM_H

#include <stdbool.h>
#include <stdint.h>

/* State captured in start-up step 3, for AT+INFO. */
typedef struct {
    uint32_t rcc_csr;
    uint32_t handoff_a, handoff_b;
    bool own_watchdog;
    bool sw2; /* DIP SW2 ON at start-up (matrix.md): the keyboard firmware adds the console */
} ik_boot_state;
extern ik_boot_state g_boot;

/* Steps 3-7 of platform.md "Start-up", run after RAM initialisation. Returns with interrupts still masked; the
 * caller brings up USB and then unmasks (step 8). May enter the updater instead of returning. */
void platform_start(void);

uint64_t platform_now_ms(void);        /* SysTick milliseconds; advances only with interrupts unmasked */
void platform_delay_us(uint32_t us);   /* busy wait on the SysTick counter; works with interrupts masked */
void platform_time_check(void);        /* from the main-loop poll: enters the updater if SysTick never ticks */
void platform_tick_hook(void);         /* called from the 1 kHz SysTick interrupt; weak, empty by default */

void platform_uid(uint8_t out[12]);

/* Hardware random bytes (RNG). 0 = ok; -1 if the RNG reports a clock or seed error or never becomes ready. */
int platform_random(uint8_t *out, unsigned n);
void platform_uid_hex(char out[25]);   /* 24 lowercase hex digits and a NUL */

/* Pin set-up in the order pins.md requires (level, type, speed, pull, AF, mode last), interrupts masked. */
typedef struct {
    uint32_t port;     /* PERIPH_GPIOx */
    unsigned pin;      /* 0-15 */
    unsigned mode;     /* GPIO_MODE_* */
    unsigned od;       /* 1 = open-drain */
    unsigned speed;    /* 0-3 */
    unsigned pull;     /* GPIO_PULL_* */
    unsigned af;       /* alternate function number */
    unsigned level;    /* output data register bit */
} ik_pin;
void pin_config(const ik_pin *p);
void pin_reset_state(uint32_t port, unsigned pin); /* analog, no pull, push-pull, low */

uint32_t irq_save(void);
void irq_restore(uint32_t primask);

/* platform.md "Leaving the image". Interrupts masked, no stack or RAM needed; never return. */
__attribute__((noreturn)) void ik_enter_updater(void);
__attribute__((noreturn)) void ik_restart(void);

/* Watchdog (failsafe.md section 1). */
void watchdog_feed(void);

/* USB peripheral reset and pin set-up (start-up step 7); pull-up stays off for at least 10 ms. */
void platform_usb_prepare(void);
/* AT+FAILTEST=USB: drop the pull-up and hold the USB peripheral in reset. */
void platform_usb_stop(void);

#endif

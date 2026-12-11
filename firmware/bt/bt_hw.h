/* Hardware side of the Bluetooth link (bt_stm32.c) and of power sensing (power_stm32.c). */
#ifndef IK_BT_HW_H
#define IK_BT_HW_H
#include <stdbool.h>
#include <stdint.h>

#include "bt.h"

void bt_hw_init(void);                      /* USART2 + pins; receive running from here on */
void bt_hw_poll(ik_bt *bt, uint64_t now);   /* drains received bytes and errors into the link */
void USART2_IRQHandler(void);

/* power.md: PC5 VBUS sense (debounced), battery measurement through PD2/PA0. */
void power_init(void);
void power_task(uint64_t now);
bool power_vbus(void);
uint16_t power_batt_cv(void);     /* 0 = none yet */
unsigned power_batt_m(void);
uint64_t power_batt_at(void);     /* time of the last measurement */
void power_measure_request(void); /* a fresh measurement (only without VBUS) */
#endif

/*
 * NOT ST's header. TinyUSB's STM32 FSDEV driver includes "stm32l4xx.h" for a handful of device symbols; this
 * clean-room stand-in supplies exactly those, from RM0394 (USB FS chapter, NVIC vector table) and the ARMv7-M
 * ARM, so that no ST CMSIS or ARM CMSIS code enters the image (REENGINEER.md; DECISIONS.md, D-USB-SHIM).
 */
#ifndef IK_STM32L4XX_SHIM_H
#define IK_STM32L4XX_SHIM_H

#include <stdint.h>

#include "../platform/regs.h"

typedef int32_t IRQn_Type;
#define USB_IRQn ((IRQn_Type)IRQ_USB_FS)

#define USB_BASE PERIPH_USB         /* USB FS device registers */
#define USB_PMAADDR PERIPH_USB_SRAM /* 1 KiB packet memory */
#define USB_BCDR_DPPU (1u << 15)    /* BCDR: embedded D+ pull-up; selects TinyUSB's BCDR connect path */

static inline void __DSB(void) { __asm volatile("dsb 0xF" ::: "memory"); }
static inline void __ISB(void) { __asm volatile("isb 0xF" ::: "memory"); }

static inline void NVIC_EnableIRQ(IRQn_Type irq)
{
    __asm volatile("" ::: "memory");
    NVIC_ISER((uint32_t)irq >> 5) = 1u << ((uint32_t)irq & 31u);
    __asm volatile("" ::: "memory");
}

static inline void NVIC_DisableIRQ(IRQn_Type irq)
{
    NVIC_ICER((uint32_t)irq >> 5) = 1u << ((uint32_t)irq & 31u);
    __DSB();
    __ISB();
}

#endif

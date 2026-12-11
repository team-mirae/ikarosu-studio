/*
 * Register map: only the registers this image touches.
 *
 * Written for ikarosu-studio from ST's RM0394 (STM32L41x/42x/43x/44x/45x/46x reference manual) and ARM's
 * ARMv7-M Architecture Reference Manual / Cortex-M4 Generic User Guide. Not derived from ST's CMSIS headers or
 * SVD files (REENGINEER.md). Every address and bit below must be checked against those manuals; the chapter
 * titles name where to look.
 */
#ifndef IK_REGS_H
#define IK_REGS_H

#include <stdint.h>

#define REG32(addr) (*(volatile uint32_t *)(uintptr_t)(addr))

/* ---- Cortex-M4 system control space (ARMv7-M ARM: SCS, SysTick, NVIC, MPU) ---- */
#define SYST_CSR            REG32(0xE000E010u) /* SysTick control and status */
#define SYST_RVR            REG32(0xE000E014u) /* reload value */
#define SYST_CVR            REG32(0xE000E018u) /* current value */
#define SYST_CSR_ENABLE     (1u << 0)
#define SYST_CSR_TICKINT    (1u << 1)
#define SYST_CSR_CLKSOURCE  (1u << 2)          /* 1 = processor clock */
#define SYST_CSR_COUNTFLAG  (1u << 16)

#define NVIC_ISER(n)        REG32(0xE000E100u + 4u * (n))
#define NVIC_ICER(n)        REG32(0xE000E180u + 4u * (n))
#define NVIC_ISPR(n)        REG32(0xE000E200u + 4u * (n))
#define NVIC_ICPR(n)        REG32(0xE000E280u + 4u * (n))
#define NVIC_IPR_BASE       0xE000E400u        /* one byte per interrupt */
#define NVIC_WORDS          8u                 /* covers 256 lines; unimplemented bits ignore writes */

#define SCB_ICSR            REG32(0xE000ED04u)
#define SCB_VTOR            REG32(0xE000ED08u)
#define SCB_AIRCR           REG32(0xE000ED0Cu)
#define SCB_CCR             REG32(0xE000ED14u)
#define SCB_SHPR3           REG32(0xE000ED20u) /* priorities of PendSV [23:16] and SysTick [31:24] */
#define SCB_SHCSR           REG32(0xE000ED24u)
#define SCB_ICSR_PENDSTCLR  (1u << 25)
#define SCB_ICSR_PENDSVCLR  (1u << 27)
#define SCB_AIRCR_VECTKEY   (0x05FAu << 16)
#define SCB_AIRCR_PRIGROUP  (7u << 8)
#define SCB_AIRCR_SYSRESETREQ (1u << 2)
#define SCB_CCR_DIV_0_TRP   (1u << 4)

#define MPU_CTRL            REG32(0xE000ED94u)
#define MPU_RNR             REG32(0xE000ED98u)
#define MPU_RBAR            REG32(0xE000ED9Cu)
#define MPU_RASR            REG32(0xE000EDA0u)
#define MPU_CTRL_ENABLE     (1u << 0)
#define MPU_CTRL_PRIVDEFENA (1u << 2)
#define MPU_RASR_ENABLE     (1u << 0)
#define MPU_RASR_SIZE(log2) ((uint32_t)((log2) - 1u) << 1) /* region of 2^log2 bytes */
#define MPU_RASR_XN         (1u << 28)                     /* AP = 000: no access */

/* ---- STM32L43x memory map (RM0394, memory map) ---- */
#define PERIPH_IWDG         0x40003000u
#define PERIPH_CRS          0x40006000u
#define PERIPH_USB          0x40006800u
#define PERIPH_USB_SRAM     0x40006C00u
#define PERIPH_PWR          0x40007000u
#define PERIPH_RCC          0x40021000u
#define PERIPH_FLASH        0x40022000u
#define PERIPH_GPIOA        0x48000000u
#define PERIPH_GPIOB        0x48000400u
#define PERIPH_GPIOC        0x48000800u
#define PERIPH_RNG          0x50060800u

/* Device electronic signature (RM0394, device electronic signature) */
#define UID_BASE            0x1FFF7590u        /* 96 bits */
#define FLASHSIZE_BASE      0x1FFF75E0u        /* KiB, low 16 bits */

/* ---- RCC (RM0394, RCC registers) ---- */
#define RCC_CR              REG32(PERIPH_RCC + 0x00u)
#define RCC_CFGR            REG32(PERIPH_RCC + 0x08u)
#define RCC_CIER            REG32(PERIPH_RCC + 0x18u)
#define RCC_AHB2RSTR        REG32(PERIPH_RCC + 0x2Cu)
#define RCC_APB1RSTR1       REG32(PERIPH_RCC + 0x38u)
#define RCC_AHB2ENR         REG32(PERIPH_RCC + 0x4Cu)
#define RCC_APB1ENR1        REG32(PERIPH_RCC + 0x58u)
#define RCC_CCIPR           REG32(PERIPH_RCC + 0x88u)
#define RCC_CSR             REG32(PERIPH_RCC + 0x94u)
#define RCC_CRRCR           REG32(PERIPH_RCC + 0x98u)

#define RCC_CR_HSION        (1u << 8)
#define RCC_CR_HSIRDY       (1u << 10)
#define RCC_CFGR_SW_MASK    (3u << 0)
#define RCC_CFGR_SW_HSI16   (1u << 0)
#define RCC_CFGR_SWS_MASK   (3u << 2)
#define RCC_CFGR_SWS_HSI16  (1u << 2)
#define RCC_CFGR_HPRE_MASK  (0xFu << 4)        /* AHB prescaler; 0 = /1 */
#define RCC_CFGR_PPRE1_MASK (7u << 8)          /* APB1 prescaler; 0 = /1 */
#define RCC_CFGR_PPRE2_MASK (7u << 11)         /* APB2 prescaler; 0 = /1 */
/* Reset bits in RCC_AHB2RSTR / RCC_APB1RSTR1 sit at the same positions as the enable bits below. */
#define RCC_AHB2_GPIOA      (1u << 0)
#define RCC_AHB2_GPIOB      (1u << 1)
#define RCC_AHB2_GPIOC      (1u << 2)
#define RCC_AHB2_RNG        (1u << 18)
#define RCC_APB1_CRS        (1u << 24)
#define RCC_APB1_USBFS      (1u << 26)
#define RCC_APB1_PWR        (1u << 28)
#define RCC_CCIPR_CLK48SEL_MASK (3u << 26)     /* 00 = HSI48 */
#define RCC_CSR_LSION       (1u << 0)
#define RCC_CSR_LSIRDY      (1u << 1)
#define RCC_CSR_RMVF        (1u << 23)
#define RCC_CSR_IWDGRSTF    (1u << 29)
#define RCC_CRRCR_HSI48ON   (1u << 0)
#define RCC_CRRCR_HSI48RDY  (1u << 1)

/* ---- PWR (RM0394, PWR registers) ---- */
#define PWR_CR1             REG32(PERIPH_PWR + 0x00u)
#define PWR_CR2             REG32(PERIPH_PWR + 0x04u)
#define PWR_SR2             REG32(PERIPH_PWR + 0x14u)
#define PWR_CR1_VOS_MASK    (3u << 9)
#define PWR_CR1_VOS_RANGE1  (1u << 9)          /* range 1: needed for the 48 MHz USB clock */
#define PWR_SR2_VOSF        (1u << 10)         /* voltage scaling in progress */
#define PWR_CR2_USV         (1u << 10)         /* VDDUSB valid: removes the USB isolation */

/* ---- FLASH interface (RM0394, FLASH registers) ---- */
#define FLASH_ACR           REG32(PERIPH_FLASH + 0x00u)
#define FLASH_OPTR          REG32(PERIPH_FLASH + 0x20u)
#define FLASH_PCROP1SR      REG32(PERIPH_FLASH + 0x24u)
#define FLASH_PCROP1ER      REG32(PERIPH_FLASH + 0x28u)
#define FLASH_WRP1AR        REG32(PERIPH_FLASH + 0x2Cu)
#define FLASH_WRP1BR        REG32(PERIPH_FLASH + 0x30u)
#define FLASH_ACR_LATENCY_MASK 7u
#define FLASH_ACR_PRFTEN    (1u << 8)
#define FLASH_ACR_ICEN      (1u << 9)
#define FLASH_ACR_DCEN      (1u << 10)

/* ---- IWDG (RM0394, IWDG registers) ---- */
#define IWDG_KR             REG32(PERIPH_IWDG + 0x00u)
#define IWDG_PR             REG32(PERIPH_IWDG + 0x04u)
#define IWDG_RLR            REG32(PERIPH_IWDG + 0x08u)
#define IWDG_SR             REG32(PERIPH_IWDG + 0x0Cu)
#define IWDG_KEY_START      0xCCCCu
#define IWDG_KEY_UNLOCK     0x5555u
#define IWDG_KEY_FEED       0xAAAAu
#define IWDG_SR_PVU         (1u << 0)
#define IWDG_SR_RVU         (1u << 1)
#define IWDG_SR_WVU         (1u << 2)

/* ---- CRS (RM0394, CRS registers) ---- */
#define CRS_CR              REG32(PERIPH_CRS + 0x00u)
#define CRS_CFGR            REG32(PERIPH_CRS + 0x04u)
#define CRS_CR_CEN          (1u << 5)
#define CRS_CR_AUTOTRIMEN   (1u << 6)
#define CRS_CFGR_SYNCSRC_MASK (3u << 28)
#define CRS_CFGR_SYNCSRC_USB  (2u << 28)       /* USB start-of-frame; also the reset value */

/* ---- RNG (RM0394, RNG registers); clocked from CLK48 (HSI48 here) ---- */
#define RNG_CR              REG32(PERIPH_RNG + 0x00u)
#define RNG_SR              REG32(PERIPH_RNG + 0x04u)
#define RNG_DR              REG32(PERIPH_RNG + 0x08u)
#define RNG_CR_RNGEN        (1u << 2)
#define RNG_SR_DRDY         (1u << 0)
#define RNG_SR_CECS         (1u << 1)
#define RNG_SR_SECS         (1u << 2)

/* ---- GPIO (RM0394, GPIO registers) ---- */
#define GPIO_MODER(p)       REG32((p) + 0x00u)
#define GPIO_OTYPER(p)      REG32((p) + 0x04u)
#define GPIO_OSPEEDR(p)     REG32((p) + 0x08u)
#define GPIO_PUPDR(p)       REG32((p) + 0x0Cu)
#define GPIO_IDR(p)         REG32((p) + 0x10u)
#define GPIO_ODR(p)         REG32((p) + 0x14u)
#define GPIO_BSRR(p)        REG32((p) + 0x18u)
#define GPIO_AFRL(p)        REG32((p) + 0x20u)
#define GPIO_AFRH(p)        REG32((p) + 0x24u)
#define GPIO_MODE_INPUT     0u
#define GPIO_MODE_OUTPUT    1u
#define GPIO_MODE_AF        2u
#define GPIO_MODE_ANALOG    3u
#define GPIO_PULL_NONE      0u
#define GPIO_PULL_UP        1u
#define GPIO_PULL_DOWN      2u

/* ---- Interrupt numbers (RM0394, NVIC chapter: STM32L43x vector table) ---- */
#define IRQ_EXTI9_5         23u                /* EXTI lines 5-9: the stick's PS/2 clock (PB5) */
#define IRQ_USART2          38u                /* the nRF52 link */
#define IRQ_USB_FS          67u
#define IRQ_COUNT           85u                /* table sized for every L4x1-L4x6 line; unused ones fail safe */

#endif

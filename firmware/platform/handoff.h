/* RAM words at the top of SRAM2 shared with PFU's updater and with our own next start-up
 * (docs/spec/platform.md "Memory map", "Hand-over words"; failsafe.md "Watchdog"). */
#ifndef IK_HANDOFF_H
#define IK_HANDOFF_H

#define IK_OWN_WORD_ADDR   0x2000FFF0u /* watchdog ownership word (ours) */
#define IK_HANDOFF_A_ADDR  0x2000FFF8u /* PFU word A: software reset by the application */
#define IK_HANDOFF_B_ADDR  0x2000FFFCu /* PFU word B: boot request */

#define IK_OWN_MAGIC       0x494B5744u /* "this image armed the watchdog and has not left deliberately" */
#define IK_HANDOFF_A_SWRST 0xAEDEAEDEu
#define IK_HANDOFF_B_STAY  0x0D15EA5Eu /* stay in PFU's updater */
/* 0xDEADBEEF in word B is stock's route into ST's ROM DFU. This image never writes it and never acts on it. */

#define IK_RAM_TOP_USABLE  0x2000FFF0u /* initial SP; nothing is linked at or above this address */

#endif

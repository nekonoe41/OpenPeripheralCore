#ifndef MC_NORMAL_EXTENDER_PINS_H
#define MC_NORMAL_EXTENDER_PINS_H

#include "mc_board.h"

/* These overrides belong exclusively to the separately built normal image.
 * mc_normal_extender_platform.c composes the existing native GPIO leaf with
 * this mapping; the master target never includes this header. */
#ifdef MC_NORMAL_EXTENDER_EV15N46A
#undef PIC32CM_MC_GPIO_STATUS
#undef PIC32CM_MC_GPIO_STATUS_PIN
#define PIC32CM_MC_GPIO_STATUS ((mcu_hal_gpio_t)UINT16_C(0x0014)) /* PA20 */
#define PIC32CM_MC_GPIO_STATUS_PIN UINT8_C(20)
#define MC_NE_SERCOM_REGS SERCOM1_REGS
#define MC_NE_SERCOM_CLOCK_ID SERCOM1_GCLK_ID_CORE
#define MC_NE_SERCOM_APBC_MASK MCLK_APBCMASK_SERCOM1_Msk
#else
#define MC_NE_SERCOM_REGS SERCOM0_REGS
#define MC_NE_SERCOM_CLOCK_ID SERCOM0_GCLK_ID_CORE
#define MC_NE_SERCOM_APBC_MASK MCLK_APBCMASK_SERCOM0_Msk
#endif

#endif

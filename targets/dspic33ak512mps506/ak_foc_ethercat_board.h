#ifndef AK_FOC_ETHERCAT_BOARD_H
#define AK_FOC_ETHERCAT_BOARD_H

#include <xc.h>
#if !defined(__dsPIC33AK512MPS506__)
#error "This FOC + LAN9253 EtherCAT image requires dsPIC33AK512MPS506"
#endif

#include <stdint.h>
#include <stdbool.h>
#include "mcu_hal/gpio.h"

/* Derived from EV17P63A dsPIC33AK512MPS506 touch profile:
 *   RA10/RP11 : LAN9253 SCS# (Software CS)
 *   RD6/RP55  : LAN9253 SCK  (SPI1 Master SCK1OUT = PPS 26)
 *   RC6/RP39  : LAN9253 SO   (SPI1 SDI1R = 39)
 *   RC7/RP40  : LAN9253 SI   (SPI1 SDO1  = PPS 25)
 *   RD7/RP56  : LAN9253 IRQ# / Status
 *   RC8/RP41  : Gate Driver Enable (active-high, safe-off = low)
 *   PG1/PG2/PG3 (dedicated HRPWM1..3 H/L): 3-phase complementary inverter
 *   ADC1 CH0/CH1/CH2: Phase U current, Phase V current, DC bus voltage
 */
#define AK_FOC_RP_LAN9253_CS      11u
#define AK_FOC_RP_LAN9253_SCK     55u
#define AK_FOC_RP_LAN9253_MISO    39u
#define AK_FOC_RP_LAN9253_MOSI    40u
#define AK_FOC_RP_LAN9253_IRQ     56u
#define AK_FOC_RP_GATE_EN         41u

#define AK_FOC_PPS_SDO1           25u
#define AK_FOC_PPS_SCK1OUT        26u

#define AK_FOC_GPIO_GATE_EN       ((mcu_hal_gpio_t)0xA501u)
#define AK_FOC_GPIO_ECAT_IRQ      ((mcu_hal_gpio_t)0xA502u)

#define AK_FOC_TICK_US            2u
#define AK_FOC_SPI_HZ             UINT32_C(2000000)

mcu_hal_status_t ak_foc_platform_init(void);
bool ak_foc_timebase_valid(void);
void ak_foc_platform_shutdown(void);

#endif

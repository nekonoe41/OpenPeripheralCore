#ifndef AK_NORMAL_EXTENDER_INTERNAL_H
#define AK_NORMAL_EXTENDER_INTERNAL_H
#include <xc.h>
#include "ak_normal_extender.h"

#ifndef AK_NE_HOOK
#define AK_NE_HOOK(event) ((void)(event))
#endif
#ifndef AK_NE_TIMER_READ
#define AK_NE_TIMER_READ() (TMR1)
#endif
enum { AK_NE_SPI_RESET = 1, AK_NE_SPI_READ, AK_NE_SPI_WRITE,
       AK_NE_ADC_POWER, AK_NE_ADC_TRIGGER, AK_NE_CLOCK_WAIT };
extern const ak_normal_extender_board_t *ak_ne_board;
bool ak_ne_pin_valid(uint8_t rp);
void ak_ne_pin_input(uint8_t rp, bool analog);
void ak_ne_pin_output(uint8_t rp, bool high);
void ak_ne_pin_write(uint8_t rp, bool high);
bool ak_ne_pin_read(uint8_t rp);
bool ak_ne_pps_output(uint8_t rp, uint8_t function);
mcu_hal_status_t ak_ne_deadline(const mcu_hal_deadline_t *deadline);
void ak_ne_hal_reset(void);
#endif

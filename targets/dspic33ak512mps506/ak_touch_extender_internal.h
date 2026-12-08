#ifndef AK_TOUCH_EXTENDER_INTERNAL_H
#define AK_TOUCH_EXTENDER_INTERNAL_H
#include <xc.h>
#include "ak_touch_extender.h"

#ifndef AK_TE_HOOK
#define AK_TE_HOOK(event) ((void)(event))
#endif
#ifndef AK_TE_TIMER_READ
#define AK_TE_TIMER_READ() (TMR1)
#endif
enum { AK_TE_SPI_RESET = 1, AK_TE_SPI_READ, AK_TE_SPI_WRITE,
       AK_TE_ADC_POWER, AK_TE_ADC_TRIGGER, AK_TE_CLOCK_WAIT };
extern const ak_touch_extender_board_t *ak_te_board;
bool ak_te_pin_valid(uint8_t rp);
void ak_te_pin_input(uint8_t rp, bool analog);
void ak_te_pin_output(uint8_t rp, bool high);
void ak_te_pin_write(uint8_t rp, bool high);
bool ak_te_pin_read(uint8_t rp);
bool ak_te_pps_output(uint8_t rp, uint8_t function);
mcu_hal_status_t ak_te_deadline(const mcu_hal_deadline_t *deadline);
bool ak_te_timebase_valid(void);
void ak_te_hal_reset(void);
#endif

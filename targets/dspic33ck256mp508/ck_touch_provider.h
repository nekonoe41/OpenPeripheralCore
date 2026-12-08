#ifndef CK_TOUCH_PROVIDER_H
#define CK_TOUCH_PROVIDER_H
#include "mcu_hal/touch.h"
/* One initialization per reset; exclusive ADC/PTG/DMA1-3/SCCP3-4 ownership. */
mcu_hal_status_t ck_touch_initialize(mcu_hal_touch_t **provider);
#endif

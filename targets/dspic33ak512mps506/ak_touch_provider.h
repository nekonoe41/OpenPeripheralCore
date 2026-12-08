#ifndef AK_MPS506_TOUCH_PROVIDER_H
#define AK_MPS506_TOUCH_PROVIDER_H
#include "mcu_hal/touch.h"

/* Three independently linked bring-up images: buttons, +slider, +wheel. */
#ifndef AK_TOUCH_STAGE
#define AK_TOUCH_STAGE 3
#endif
#if AK_TOUCH_STAGE < 1 || AK_TOUCH_STAGE > 3
#error "AK_TOUCH_STAGE must be 1 (buttons), 2 (+slider), or 3 (+wheel)"
#endif
#define AK_TOUCH_SENSOR_COUNT (2u + 3u * (AK_TOUCH_STAGE - 1u))
#define AK_TOUCH_SCROLLER_COUNT (AK_TOUCH_STAGE - 1u)
#define AK_TOUCH_SENSOR_MASK ((UINT32_C(1) << AK_TOUCH_SENSOR_COUNT) - 1u)
#define AK_TOUCH_SCAN_TICKS 10000u       /* 20 ms at 2 us/tick */
#define AK_TOUCH_ACQUIRE_TIMEOUT 50000u /* 100 ms; independent of scan period */
#define AK_TOUCH_MAX_AGE 125000u         /* 250 ms; never a stale OK sample */
#define AK_TOUCH_ADC_CLOCK_HZ 320000000u
extern mcu_hal_touch_t ak_touch_provider;
mcu_hal_status_t ak_touch_provider_initialize(void);

/* Exact hardware clock/pin owner; separated so host tests can exercise the
 * real orchestration against official API declarations using test doubles. */
mcu_hal_status_t ak_touch_hardware_start(void);
mcu_hal_status_t ak_touch_hardware_check(void);
void ak_touch_hardware_quiesce(void);
void ak_touch_hardware_stop(void);
#endif

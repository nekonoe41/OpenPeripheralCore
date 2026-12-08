#ifndef CK_TOUCH_CLOCK_H
#define CK_TOUCH_CLOCK_H
#include <stdbool.h>
#include "mcu_hal/status.h"
/* Reset-only, separate native-touch image. begin never waits for oscillator
 * hardware. The caller polls is_ready with all outputs unarmed. */
mcu_hal_status_t ck_touch_clock_begin(void);
bool ck_touch_clock_is_ready(void);
#endif

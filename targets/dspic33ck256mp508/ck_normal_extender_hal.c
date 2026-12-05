/* Separate normal-Extender composition. Compile this file INSTEAD OF ck_hal.c
 * for the DM330030 evaluation image. Including the unchanged native source
 * retains its GPIO/ADC behavior while changing only its private GPIO binding.
 * The master image continues to compile ck_hal.c directly with RD3.
 */
#include "ck_normal_extender.h"
#if !defined(CK_NORMAL_EXTENDER_DM330030)
#error "ck_normal_extender_hal.c requires CK_NORMAL_EXTENDER_DM330030"
#endif
#undef CK_GPIO_STATUS_MASK
#define CK_GPIO_STATUS_MASK CK_NE_GPIO_MASK
#include "ck_hal.c"

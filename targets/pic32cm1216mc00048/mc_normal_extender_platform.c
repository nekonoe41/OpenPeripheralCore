/* Normal-image-only composition. Compile this INSTEAD OF mc_platform.c for
 * EV15N46A, so PA19 belongs to link SCK and logical GPIO uses PA20. The native
 * register implementation is reused unchanged; no second GPIO stack. */
#ifndef MC_NORMAL_EXTENDER_EV15N46A
#error "This composition is only for the EV15N46A normal-extender image"
#endif
#include "mc_normal_extender_pins.h"
#include "mc_platform.c"

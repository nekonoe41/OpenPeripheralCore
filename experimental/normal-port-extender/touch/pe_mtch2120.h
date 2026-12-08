#ifndef PE_MTCH2120_ADAPTER_H
#define PE_MTCH2120_ADAPTER_H
#include "mcu_hal/touch.h"
#include "mtch2120.h"

/* Common Touch bridge. BTNSTA is one 16-bit acquisition. Cross-bank raw and
 * reference diagnostics are intentionally not advertised as a coherent frame.
 * This adapter never exposes MTCH's buttons as native sliders or wheels.
 */
typedef struct {
    mtch2120_t *device;
    mcu_hal_tick_t last_tick;
    uint32_t resolution_us, now_ms, fraction_us;
    bool probed, operation_started, stopped;
    mcu_hal_status_t failure;
} pe_mtch2120_t;

/* Initialize the MTCH device/transport before binding. First foreground service
 * probes the real chip. Capabilities describe the configured provider; no touch
 * sample is available until a successful identity/configuration probe and read.
 * No automatic reprobe after an error; unbind and explicitly reinitialize.
 */
mcu_hal_status_t pe_mtch2120_bind(mcu_hal_touch_t *touch, pe_mtch2120_t *adapter,
    mtch2120_t *device, mcu_hal_tick_t max_age_ticks);
#endif

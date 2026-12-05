#include "mcu_hal/adc.h"

mcu_hal_status_t mcu_hal_adc_raw_to_uv(uint16_t raw, uint16_t full_scale,
                                       uint32_t reference_uv, uint32_t *uv) {
    uint32_t quotient;
    uint32_t remainder;
    uint32_t scaled_remainder;

    if (uv == 0 || full_scale == 0u || raw > full_scale || reference_uv == 0u) {
        return MCU_HAL_EINVAL;
    }
    /* Exact 32-bit decomposition avoids 64-bit software division on 8/16-bit
     * targets while preserving identical round-to-nearest results.
     * Since raw <= full_scale <= 65535 and remainder < full_scale,
     * raw * remainder + (full_scale / 2) <= 65535 * 65534 + 32767 < UINT32_MAX. */
    quotient = reference_uv / (uint32_t)full_scale;
    remainder = reference_uv - (quotient * (uint32_t)full_scale);
    scaled_remainder = ((uint32_t)raw * remainder) + ((uint32_t)full_scale / 2u);
    *uv = ((uint32_t)raw * quotient) + (scaled_remainder / (uint32_t)full_scale);
    return MCU_HAL_OK;
}

#include "pe_mtch2120.h"
#include <string.h>

static mcu_hal_status_t map_status(mtch2120_status_t status)
{
    switch (status) {
    case MTCH2120_OK: return MCU_HAL_OK;
    case MTCH2120_PENDING: case MTCH2120_BUSY: case MTCH2120_NO_SAMPLE:
        return MCU_HAL_EBUSY;
    case MTCH2120_TIMEOUT: case MTCH2120_STALE: return MCU_HAL_ETIMEOUT;
    case MTCH2120_NACK: return MCU_HAL_ENACK;
    case MTCH2120_ARBITRATION: return MCU_HAL_ECOLLISION;
    case MTCH2120_BAD_ARGUMENT: return MCU_HAL_EINVAL;
    case MTCH2120_UNSUPPORTED_CONFIG: case MTCH2120_UNREVIEWED_VERSION:
        return MCU_HAL_ENOTSUP;
    case MTCH2120_NOT_READY: case MTCH2120_CANCELLED: return MCU_HAL_ESTATE;
    default: return MCU_HAL_EIO;
    }
}

static void cancel(void *context)
{
    pe_mtch2120_t *a = context;
    mtch2120_cancel(a->device);
    a->stopped = true; a->failure = MCU_HAL_ESTATE;
}

static mcu_hal_status_t poll(void *context, mcu_hal_touch_frame_t *frame)
{
    pe_mtch2120_t *a = context;
    mcu_hal_tick_t now;
    mtch2120_snapshot_t sample;
    mtch2120_status_t result;
    mcu_hal_status_t status;
    uint64_t elapsed_us;
    if (a->stopped) return a->failure;
    status = mcu_hal_time_now(&now);
    if (status != MCU_HAL_OK || mcu_hal_time_resolution_us() != a->resolution_us) {
        cancel(a);
        return status != MCU_HAL_OK ? status : MCU_HAL_ESTATE;
    }
    /* Convert the modular native delta, not the absolute wrapping tick value. */
    elapsed_us = (uint64_t)mcu_hal_elapsed(now, a->last_tick) * a->resolution_us + a->fraction_us;
    a->last_tick = now;
    a->now_ms += (uint32_t)(elapsed_us / 1000u);
    a->fraction_us = (uint32_t)(elapsed_us % 1000u);
    if (!a->operation_started) {
        result = a->probed ? mtch2120_request_snapshot(a->device, a->now_ms, false) :
                            mtch2120_probe(a->device, a->now_ms);
        if (result != MTCH2120_PENDING) { a->stopped = true; a->failure = map_status(result); return a->failure; }
        a->operation_started = true;
        return MCU_HAL_EBUSY;
    }
    result = mtch2120_service(a->device, a->now_ms);
    if (result == MTCH2120_PENDING) return MCU_HAL_EBUSY;
    a->operation_started = false;
    if (a->probed && (result == MTCH2120_CALIBRATING || result == MTCH2120_INCONSISTENT)) {
        /* A current invalidity observation, never a fabricated key release.
         * The next service starts another sample; unrelated outputs keep their
         * own lease. The SPI summary always includes valid_sensors.
         */
        memset(frame, 0, sizeof(*frame));
        if (result == MTCH2120_CALIBRATING) frame->calibrating_sensors = a->device->profile.button_mask;
        else frame->fault_sensors = a->device->profile.button_mask;
        return MCU_HAL_OK;
    }
    if (result != MTCH2120_OK) { a->stopped = true; a->failure = map_status(result); return a->failure; }
    if (!a->probed) { a->probed = true; return MCU_HAL_EBUSY; }
    result = mtch2120_get_snapshot(a->device, a->now_ms, &sample);
    if (result != MTCH2120_OK) { a->stopped = true; a->failure = map_status(result); return a->failure; }
    memset(frame, 0, sizeof(*frame));
    frame->valid_sensors = sample.button_mask;
    frame->buttons = sample.buttons;
    return MCU_HAL_OK;
}

mcu_hal_status_t pe_mtch2120_bind(mcu_hal_touch_t *touch, pe_mtch2120_t *a,
    mtch2120_t *device, mcu_hal_tick_t max_age_ticks)
{
    mcu_hal_touch_caps_t caps = {0};
    mcu_hal_touch_ops_t ops = {poll, cancel};
    mcu_hal_tick_t now;
    mcu_hal_status_t status;
    if (!touch || !a || !device || !device->initialized || device->active)
        return MCU_HAL_EINVAL;
    status = mcu_hal_time_now(&now);
    if (status != MCU_HAL_OK) return status;
    if (touch->bound) return MCU_HAL_EBUSY;
    memset(a, 0, sizeof(*a));
    a->device = device; a->last_tick = now;
    a->resolution_us = mcu_hal_time_resolution_us();
    caps.features = MCU_HAL_TOUCH_CAP_BUTTONS;
    caps.sensor_mask = caps.button_mask = device->profile.button_mask;
    return mcu_hal_touch_bind(touch, &caps, &ops, a, max_age_ticks);
}

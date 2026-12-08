/* Project-owned orchestration against Microchip Touch 4.4.0 public APIs.
 * Acquisition, key detection, calibration and slider/wheel calculation are
 * performed exclusively by the linked official libraries. Vendor assets are
 * external build inputs; this file is not generated from a vendor template. */
#include "ak_touch_provider.h"
#include "qtm_acq_dspic33a_0x0051_api.h"
#include "qtm_touch_key_0x0002_api.h"
#include "qtm_scroller_0x000b_api.h"
#include <string.h>

#if !defined(__dsPIC33AK512MPS506__)
#error "AK touch provider requires the exact dsPIC33AK512MPS506 ABI"
#endif

mcu_hal_touch_t ak_touch_provider;
static qtm_acq_node_data_t nodes[AK_TOUCH_SENSOR_COUNT];
static qtm_touch_key_data_t keys[AK_TOUCH_SENSOR_COUNT];
static uint32_t raw[AK_TOUCH_SENSOR_COUNT];
static qtm_touch_key_group_data_t key_group_data;
static qtm_scroller_data_t scrollers[2];
static qtm_scroller_group_data_t scroller_group_data;

/* Initial evaluation settings, not tuning evidence. Y uses CVDAN numbering;
 * X(6) selects CVDTX6 (RB6), not CVDAN6. A separate shield is shared by all
 * nodes; other sensing electrodes are not driven as Shield+. */
#define NODE(cvd) { X(6), Y(cvd), 32u, NODE_GAIN(GAIN_1), FILTER_LEVEL_16 }
static qtm_acq_dspic33a_node_config_t node_config[AK_TOUCH_SENSOR_COUNT] = {
    NODE(23), NODE(2),
#if AK_TOUCH_STAGE >= 2
    NODE(8), NODE(11), NODE(1),
#endif
#if AK_TOUCH_STAGE >= 3
    NODE(3), NODE(4), NODE(5),
#endif
};
#undef NODE
static qtm_acq_node_group_config_t node_group = {
    AK_TOUCH_SENSOR_COUNT, NODE_SELFCAP_SHIELD, FREQ_SEL_0
};
static qtm_acq_dspic33a_device_config_t device = {
    .adc_clk_src = FRC, .adc_clk_src_freq = AK_TOUCH_ADC_CLOCK_HZ,
    .device_id = DSPIC33_DEVICE_IDENTIFIER
};
static qtm_acquisition_control_t acquisition = {
    &node_group, node_config, nodes, &device
};
static qtm_touch_key_group_config_t key_group = {
    AK_TOUCH_SENSOR_COUNT, 4u, 0u, 5u, RECAL_100, 20u, 5u, 20u,
    REBURST_UNRESOLVED
};
/* Independent buttons, and an AKS group for each three-electrode scroller. */
static qtm_touch_key_config_t key_config[AK_TOUCH_SENSOR_COUNT] = {
    {20u, HYST_25, NO_AKS_GROUP}, {20u, HYST_25, NO_AKS_GROUP},
#if AK_TOUCH_STAGE >= 2
    {20u, HYST_25, AKS_GROUP_1}, {20u, HYST_25, AKS_GROUP_1},
    {20u, HYST_25, AKS_GROUP_1},
#endif
#if AK_TOUCH_STAGE >= 3
    {20u, HYST_25, AKS_GROUP_2}, {20u, HYST_25, AKS_GROUP_2},
    {20u, HYST_25, AKS_GROUP_2},
#endif
};
static qtm_touch_key_control_t key_control = {
    &key_group_data, &key_group, keys, key_config
};
static qtm_scroller_group_config_t scroller_group = {keys, AK_TOUCH_SCROLLER_COUNT};
static qtm_scroller_config_t scroller_config[2] = {
    {SCROLLER_TYPE_SLIDER, 2u, 3u,
        SCROLLER_RESOL_DEADBAND(SCR_RESOL_8_BIT, SCR_DB_10_PERCENT), 8u, 20u},
    {SCROLLER_TYPE_WHEEL, 5u, 3u,
        SCROLLER_RESOL_DEADBAND(SCR_RESOL_8_BIT, SCR_DB_10_PERCENT), 8u, 20u}
};
static qtm_scroller_control_t scroller_control = {
    &scroller_group_data, &scroller_group, scrollers, scroller_config
};
static const mcu_hal_touch_caps_t caps = {
    .features = MCU_HAL_TOUCH_CAP_BUTTONS | MCU_HAL_TOUCH_CAP_RAW
#if AK_TOUCH_STAGE >= 2
        | MCU_HAL_TOUCH_CAP_SLIDER
#endif
#if AK_TOUCH_STAGE >= 3
        | MCU_HAL_TOUCH_CAP_WHEEL
#endif
        ,
    .sensor_mask = AK_TOUCH_SENSOR_MASK, .button_mask = 3u,
    .scroller_count = AK_TOUCH_SCROLLER_COUNT,
    .scrollers = {
        {0x1cu, MCU_HAL_TOUCH_SLIDER, 8u},
        {0xe0u, MCU_HAL_TOUCH_WHEEL, 8u}
    }
};

static volatile bool completed;
static bool initialized, vendor_started, in_flight, reburst;
static mcu_hal_tick_t timer_at, scan_at, started_at;
static mcu_hal_status_t health;

static void complete_callback(void) { completed = true; }

static mcu_hal_status_t vendor_status(touch_ret_t status)
{
    if (status == TOUCH_SUCCESS) return MCU_HAL_OK;
    if (status == TOUCH_ACQ_INCOMPLETE) return MCU_HAL_EBUSY;
    if (status == TOUCH_INVALID_INPUT_PARAM || status == TOUCH_INVALID_POINTER)
        return MCU_HAL_EINVAL;
    if (status == TOUCH_INVALID_LIB_STATE) return MCU_HAL_ESTATE;
    return MCU_HAL_EIO;
}

static void cancel(void *context)
{
    (void)context;
    /* Disable the IRQ before deinit: the callback cannot race lifetime reset. */
    ak_touch_hardware_quiesce();
    if (vendor_started) {
        qtm_disable_touch();
        qtm_itc_de_init();
    }
    ak_touch_hardware_stop();
    initialized = vendor_started = in_flight = completed = reburst = false;
}

static mcu_hal_status_t fail(mcu_hal_status_t status)
{
    cancel(NULL);
    if (status == MCU_HAL_EBUSY) status = MCU_HAL_ESTATE;
    health = status;
    return status;
}

static void snapshot(mcu_hal_touch_frame_t *frame)
{
    unsigned i;
    memset(frame, 0, sizeof(*frame));
    for (i = 0; i < AK_TOUCH_SENSOR_COUNT; ++i) {
        const uint32_t bit = UINT32_C(1) << i;
        const uint8_t acq = nodes[i].node_acq_status;
        const uint8_t state = keys[i].sensor_state;
        if ((acq & NODE_CAL_ERROR) || state == QTM_KEY_STATE_CAL_ERR ||
            !(acq & NODE_ENABLED) || state == QTM_KEY_STATE_DISABLE ||
            state == QTM_KEY_STATE_SUSPEND) {
            frame->fault_sensors |= bit;
        } else if ((acq & NODE_CAL_MASK) || state == QTM_KEY_STATE_INIT ||
                   state == QTM_KEY_STATE_CAL) {
            frame->calibrating_sensors |= bit;
        } else if (state == QTM_KEY_STATE_NO_DET || state == QTM_KEY_STATE_FILT_IN ||
                   state == QTM_KEY_STATE_DETECT || state == QTM_KEY_STATE_FILT_OUT ||
                   state == QTM_KEY_STATE_ANTI_TCH) {
            frame->valid_sensors |= bit;
            frame->signal[i] = nodes[i].node_acq_signals;
            frame->reference[i] = keys[i].channel_reference;
            if (i < 2u && (state & KEY_TOUCHED_MASK)) frame->buttons |= bit;
        } else frame->fault_sensors |= bit;
    }
    for (i = 0; i < caps.scroller_count; ++i) {
        const uint32_t mask = caps.scrollers[i].sensor_mask;
        if ((frame->valid_sensors & mask) == mask) {
            frame->scrollers[i].valid = true;
            if (scrollers[i].scroller_status & SCROLLER_TOUCH_ACTIVE) {
                frame->scrollers[i].detected = true;
                frame->scrollers[i].position = scrollers[i].position;
            }
        }
    }
}

static mcu_hal_status_t poll(void *context, mcu_hal_touch_frame_t *frame)
{
    mcu_hal_tick_t now, elapsed_ms;
    mcu_hal_status_t status;
    touch_ret_t result;
    unsigned i;
    (void)context;
    if (!initialized) return health;
    status = ak_touch_hardware_check();
    if (status != MCU_HAL_OK) return fail(status);
    status = mcu_hal_time_now(&now);
    if (status != MCU_HAL_OK) return fail(status);
    elapsed_ms = (mcu_hal_tick_t)(now - timer_at) / 500u;
    if (elapsed_ms > UINT16_MAX) return fail(MCU_HAL_ETIMEOUT);
    if (elapsed_ms) {
        qtm_update_qtlib_timer((uint16_t)elapsed_ms);
        timer_at += elapsed_ms * 500u; /* retain fractional milliseconds */
    }
    /* Without an ISR timestamp we conservatively reject completion observed
     * at/after the scan deadline. A late callback cannot refresh stale data. */
    if (in_flight && mcu_hal_timeout_expired(now, started_at, AK_TOUCH_ACQUIRE_TIMEOUT))
        return fail(MCU_HAL_ETIMEOUT);
    if (in_flight && completed) {
        completed = false;
        in_flight = false;
        result = qtm_acquisition_process();
        if (result != TOUCH_SUCCESS) return fail(vendor_status(result));
        result = qtm_key_sensors_process(&key_control);
        if (result != TOUCH_SUCCESS) return fail(vendor_status(result));
        if (AK_TOUCH_SCROLLER_COUNT) {
            result = qtm_scroller_process(&scroller_control);
            if (result != TOUCH_SUCCESS) return fail(vendor_status(result));
        }
        status = mcu_hal_time_now(&now);
        if (status != MCU_HAL_OK) return fail(status);
        if (mcu_hal_timeout_expired(now, started_at, AK_TOUCH_ACQUIRE_TIMEOUT))
            return fail(MCU_HAL_ETIMEOUT);
        reburst = (key_group_data.qtm_keys_status & QTM_KEY_REBURST) != 0u;
        for (i = 0; i < caps.scroller_count; ++i)
            reburst |= (scrollers[i].scroller_status & SCROLLER_REBURST) != 0u;
        snapshot(frame);
        return MCU_HAL_OK;
    }
    if (in_flight) {
        return MCU_HAL_EBUSY;
    }
    if (!reburst && !mcu_hal_timeout_expired(now, scan_at, AK_TOUCH_SCAN_TICKS))
        return MCU_HAL_EBUSY;
    completed = false;
    in_flight = true; /* Set before call; completion may arrive in its IRQ. */
    result = qtm_itc_start_measurement_seq(&acquisition, complete_callback);
    if (result != TOUCH_SUCCESS) {
        in_flight = false;
        /* An unexpected vendor busy state is an ownership error: there is no
         * other acquisition owner in this image. Fail closed rather than spin. */
        status = vendor_status(result);
        return fail(status == MCU_HAL_EBUSY ? MCU_HAL_ESTATE : status);
    }
    started_at = scan_at = now;
    reburst = false;
    return MCU_HAL_EBUSY;
}

mcu_hal_status_t ak_touch_provider_initialize(void)
{
    unsigned i;
    mcu_hal_status_t status;
    touch_ret_t result;
    const mcu_hal_touch_ops_t ops = {poll, cancel};
    if (initialized || ak_touch_provider.bound) return MCU_HAL_EBUSY;
    if (!mcu_hal_time_is_bound()) return MCU_HAL_ESTATE;
    memset(nodes, 0, sizeof(nodes)); memset(keys, 0, sizeof(keys));
    memset(raw, 0, sizeof(raw)); memset(scrollers, 0, sizeof(scrollers));
    memset(&key_group_data, 0, sizeof(key_group_data));
    memset(&scroller_group_data, 0, sizeof(scroller_group_data));
    completed = in_flight = reburst = false;
    status = ak_touch_hardware_start();
    if (status != MCU_HAL_OK) return status;
    vendor_started = true;
    result = qtm_itc_init_acquisition_module(&acquisition);
    if (result != TOUCH_SUCCESS) return fail(vendor_status(result));
    status = ak_touch_hardware_check();
    if (status != MCU_HAL_OK) return fail(status);
    result = qtm_itc_qtlib_assign_signal_memory(raw);
    if (result != TOUCH_SUCCESS) return fail(vendor_status(result));
    result = qtm_update_acq_freq_delay(1u);
    if (result != TOUCH_SUCCESS) return fail(vendor_status(result));
    for (i = 0; i < AK_TOUCH_SENSOR_COUNT; ++i) {
        result = qtm_enable_sensor_node(&acquisition, (uint16_t)i);
        if (result != TOUCH_SUCCESS) return fail(vendor_status(result));
        result = qtm_calibrate_sensor_node(&acquisition, (uint16_t)i);
        if (result != TOUCH_SUCCESS) return fail(vendor_status(result));
        result = qtm_init_sensor_key(&key_control, (uint8_t)i, &nodes[i]);
        if (result != TOUCH_SUCCESS) return fail(vendor_status(result));
    }
    if (AK_TOUCH_SCROLLER_COUNT) {
        result = qtm_init_scroller_module(&scroller_control);
        if (result != TOUCH_SUCCESS) return fail(vendor_status(result));
    }
    status = mcu_hal_time_now(&timer_at);
    if (status != MCU_HAL_OK) return fail(status);
    scan_at = timer_at - AK_TOUCH_SCAN_TICKS;
    health = MCU_HAL_EBUSY;
    initialized = true;
    status = mcu_hal_touch_bind(&ak_touch_provider, &caps, &ops, NULL, AK_TOUCH_MAX_AGE);
    if (status != MCU_HAL_OK) return fail(status);
    return MCU_HAL_OK;
}

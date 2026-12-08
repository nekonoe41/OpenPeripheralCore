/* Original Extender adapter. Acquisition, calibration, detection and position
 * processing are performed exclusively by the externally supplied Microchip
 * Touch 4.4.0 archives. No vendor algorithm/template is reproduced here. */
#include <xc.h>
#include <string.h>
#include "ck_touch_provider.h"
#include "ck_touch_clock.h"
#include "ck_touch_config.h" /* own manifest-generated configuration */
#include "qtm_acq_dspic33c_ptg_0x004d_api.h"
#include "qtm_touch_key_0x0002_api.h"
#include "qtm_scroller_0x000b_api.h"

#if !defined(__dsPIC33CK256MP508__) || !defined(CK_NATIVE_TOUCH)
#error "CK touch requires the exact CK256MP508 native-touch image"
#endif

static mcu_hal_touch_t touch;
static volatile uint8_t acquisition_complete;
static bool initialized, acquisition_active;
static mcu_hal_status_t failure;
static mcu_hal_tick_t timer_epoch, scan_epoch, acquisition_epoch;
static uint32_t signals[CK_TOUCH_NODE_COUNT];
static uint16_t cvd_scan[2u * 64u];
/* Read only after vendor initialization. Port-code interpretation and actual
 * electrode routing remain an on-board check; no guessed port enum is used. */
volatile uint8_t ck_touch_observed_pin_map[CK_TOUCH_NODE_COUNT + 2u];
static const uint8_t analog_channels[CK_TOUCH_NODE_COUNT] = CK_TOUCH_AN_CHANNELS;
static qtm_acq_node_data_t nodes[CK_TOUCH_NODE_COUNT];
static qtm_touch_key_data_t keys[CK_TOUCH_NODE_COUNT];
static qtm_acq_dspic33c_node_config_t node_config[CK_TOUCH_NODE_COUNT] =
    CK_TOUCH_NODE_INITIALIZERS;
static qtm_touch_key_config_t key_config[CK_TOUCH_NODE_COUNT];
static qtm_acq_node_group_config_t acquisition_config = {
    CK_TOUCH_NODE_COUNT, NODE_SELFCAP_SHIELD, FREQ_SEL_0
};
/* At FOSC32, shared core is16MHz and FP16MHz. Three DMA clocks plus three
 * PTG strobe clocks would coincide at6 clocks; a seventh prevents the shield
 * edge preceding charge sharing (Touch4.4 timing convention).
 * This is a bench starting profile, not measured shield/settling timing. */
static qtm_acq_dspic33c_device_config_t device_config = {
    FOSC, 32000000UL, DSPIC33_CK256MP, CK_TOUCH_PARTNER_AN, 3u, 7u, cvd_scan
};
static qtm_acquisition_control_t acquisition = {
    &acquisition_config, node_config, nodes, &device_config
};
static qtm_touch_key_group_data_t key_group;
static qtm_touch_key_group_config_t key_group_config = {
    CK_TOUCH_NODE_COUNT, 2u, 0u, 5u, RECAL_50, 20u, 5u, 20u, REBURST_UNRESOLVED
};
static qtm_touch_key_control_t key_control = {
    &key_group, &key_group_config, keys, key_config
};
#if CK_TOUCH_SCROLLER_COUNT > 0
static qtm_scroller_config_t scroller_config[CK_TOUCH_SCROLLER_COUNT] = {
    {SCROLLER_TYPE_SLIDER, 2u, 3u,
     SCROLLER_RESOL_DEADBAND(SCR_RESOL_8_BIT, SCR_DB_10_PERCENT), 1u, 20u},
#if CK_TOUCH_SCROLLER_COUNT > 1
    {SCROLLER_TYPE_WHEEL, 5u, 3u,
     SCROLLER_RESOL_DEADBAND(SCR_RESOL_8_BIT, SCR_DB_NONE), 1u, 20u},
#endif
};
static qtm_scroller_data_t scrollers[CK_TOUCH_SCROLLER_COUNT];
static qtm_scroller_group_data_t scroller_group;
static qtm_scroller_group_config_t scroller_group_config = {
    keys, CK_TOUCH_SCROLLER_COUNT
};
static qtm_scroller_control_t scroller_control = {
    &scroller_group, &scroller_group_config, scrollers, scroller_config
};
#endif

static void complete(void) { acquisition_complete = 1u; }

#if defined(CK_TOUCH_HOST_TEST)
void _PTG0Interrupt(void)
#else
void __attribute__((interrupt, no_auto_psv)) _PTG0Interrupt(void)
#endif
{
    qtm_dspic33c_touch_handler_eoc();
}

static void cancel(void *context)
{
    (void)context;
    /* Stop the owned trigger source first, then prevent late completion.
     * Other DMA channels and the Extender monotonic timer are untouched. */
    _PTG0IE = 0u;
    PTGCSTbits.PTGSTRT = 0u;
    PTGCSTbits.PTGEN = 0u;
    DMACH1bits.CHEN = 0u;
    DMACH2bits.CHEN = 0u;
    DMACH3bits.CHEN = 0u;
    CCP3CON1Lbits.CCPON = 0u;
    CCP4CON1Lbits.CCPON = 0u;
    ADCON1Lbits.ADON = 0u;
    TRISA |= CK_TOUCH_PORT_A_MASK;
    TRISB |= CK_TOUCH_PORT_B_MASK;
    TRISC |= CK_TOUCH_PORT_C_MASK;
    TRISD |= CK_TOUCH_PORT_D_MASK;
    /* The vendor disable_touch API waits indefinitely for PTGBUSY. Our
     * exclusive-resource stop is deliberately direct; de_init resets only
     * library state in the pinned4.4 archive and does not wait on hardware. */
    if (initialized) qtm_cvd_de_init();
    _PTG0IE = 0u;
    _PTG0IF = 0u;
    initialized = false;
    acquisition_active = false;
    acquisition_complete = 0u;
}

static mcu_hal_status_t fail(mcu_hal_status_t status)
{
    failure = status;
    cancel(NULL);
    return status;
}

static void make_frame(mcu_hal_touch_frame_t *frame)
{
    unsigned i;
    memset(frame, 0, sizeof(*frame));
    for (i = 0u; i < CK_TOUCH_NODE_COUNT; ++i) {
        const uint32_t bit = UINT32_C(1) << i;
        const uint8_t state = keys[i].sensor_state;
        const uint8_t node = nodes[i].node_acq_status;
        if ((node & NODE_CAL_ERROR) || state == QTM_KEY_STATE_CAL_ERR) {
            frame->fault_sensors |= bit;
        } else if ((node & NODE_CAL_MASK) || state == QTM_KEY_STATE_INIT ||
                   state == QTM_KEY_STATE_CAL) {
            frame->calibrating_sensors |= bit;
        } else if ((node & NODE_ENABLED) &&
                   (state == QTM_KEY_STATE_NO_DET || state == QTM_KEY_STATE_FILT_IN ||
                    state == QTM_KEY_STATE_DETECT || state == QTM_KEY_STATE_FILT_OUT ||
                    state == QTM_KEY_STATE_ANTI_TCH)) {
            frame->valid_sensors |= bit;
            frame->signal[i] = nodes[i].node_acq_signals;
            frame->reference[i] = keys[i].channel_reference;
            if (i < 2u && (state & KEY_TOUCHED_MASK)) frame->buttons |= bit;
        } else {
            /* This image never requests disabled or suspended nodes. */
            frame->fault_sensors |= bit;
        }
    }
#if CK_TOUCH_SCROLLER_COUNT > 0
    for (i = 0u; i < CK_TOUCH_SCROLLER_COUNT; ++i) {
        const uint32_t mask = i == 0u ? UINT32_C(0x1c) : UINT32_C(0xe0);
        frame->scrollers[i].valid = (frame->valid_sensors & mask) == mask;
        frame->scrollers[i].detected = frame->scrollers[i].valid &&
            ((scrollers[i].scroller_status & SCROLLER_TOUCH_ACTIVE) != 0u);
        if (frame->scrollers[i].detected)
            frame->scrollers[i].position = scrollers[i].position;
    }
#endif
}

static mcu_hal_status_t poll(void *context, mcu_hal_touch_frame_t *frame)
{
    mcu_hal_tick_t now, elapsed_ms;
    touch_ret_t result;
    (void)context;
    if (failure != MCU_HAL_OK) return failure;
    if (!initialized || !ck_touch_clock_is_ready()) return fail(MCU_HAL_ESTATE);
    if (mcu_hal_time_now(&now) != MCU_HAL_OK) return fail(MCU_HAL_ESTATE);
    elapsed_ms = (now - timer_epoch) / 1000u;
    /* A long scheduling gap invalidates acquisition and drift timing. Never
     * truncate an elapsed time silently to the library's16-bit millisecond API. */
    if (elapsed_ms > 100u) return fail(MCU_HAL_ETIMEOUT);
    if (elapsed_ms) {
        qtm_update_qtlib_timer((uint16_t)elapsed_ms);
        timer_epoch += elapsed_ms * 1000u;
    }
    /* A completion flag cannot restart the whole-acquisition deadline. With
     * no ISR timestamp, conservatively reject an overdue foreground result. */
    if (acquisition_active &&
        (now - acquisition_epoch) >= CK_TOUCH_ACQUISITION_TIMEOUT_US)
        return fail(MCU_HAL_ETIMEOUT);
    if (acquisition_complete) {
        acquisition_complete = 0u;
        acquisition_active = false;
        result = qtm_acquisition_process();
        if (result != TOUCH_SUCCESS) return fail(MCU_HAL_EIO);
        result = qtm_key_sensors_process(&key_control);
        if (result != TOUCH_SUCCESS) return fail(MCU_HAL_EIO);
#if CK_TOUCH_SCROLLER_COUNT > 0
        result = qtm_scroller_process(&scroller_control);
        if (result != TOUCH_SUCCESS) return fail(MCU_HAL_EIO);
#endif
        if (mcu_hal_time_now(&now) != MCU_HAL_OK) return fail(MCU_HAL_ESTATE);
        if ((now - acquisition_epoch) >= CK_TOUCH_ACQUISITION_TIMEOUT_US)
            return fail(MCU_HAL_ETIMEOUT);
        make_frame(frame);
        /* Reburst is scheduled for a subsequent service step, so transport
         * gets a chance to progress between every acquisition and processing. */
        if (key_group.qtm_keys_status & 0x80u) scan_epoch = now - CK_TOUCH_SCAN_US;
#if CK_TOUCH_SCROLLER_COUNT > 0
        if (scroller_group.scroller_group_status & SCROLLER_REBURST)
            scan_epoch = now - CK_TOUCH_SCAN_US;
#endif
        return MCU_HAL_OK;
    }
    if (acquisition_active) {
        return MCU_HAL_EBUSY;
    }
    if ((now - scan_epoch) < CK_TOUCH_SCAN_US) return MCU_HAL_EBUSY;
    /* config_update inside vendor start waits for PTGBUSY to clear. There is
     * no other trigger owner, so an idle/busy disagreement is a hard fault. */
    if (PTGCSTbits.PTGBUSY) return fail(MCU_HAL_ESTATE);
    acquisition_epoch = scan_epoch = now;
    acquisition_active = true;
    result = qtm_cvd_start_measurement_seq(&acquisition, complete);
    if (result != TOUCH_SUCCESS) return fail(MCU_HAL_EIO);
    return MCU_HAL_EBUSY;
}

mcu_hal_status_t ck_touch_initialize(mcu_hal_touch_t **provider)
{
    mcu_hal_touch_caps_t caps;
    mcu_hal_touch_ops_t ops = {poll, cancel};
    unsigned i;
    touch_ret_t result;
    if (!provider) return MCU_HAL_EINVAL;
    *provider = NULL;
    if (touch.bound || initialized) return MCU_HAL_EBUSY;
    if (!ck_touch_clock_is_ready() || !mcu_hal_time_is_bound()) return MCU_HAL_ESTATE;
    if (ADCON1Lbits.ADON || PTGCSTbits.PTGEN ||
        DMACH1bits.CHEN || DMACH2bits.CHEN || DMACH3bits.CHEN ||
        CCP3CON1Lbits.CCPON || CCP4CON1Lbits.CCPON) return MCU_HAL_EBUSY;
    _ADC1MD = 0u;
    _PTGMD = 0u;
    _CCP3MD = 0u;
    _CCP4MD = 0u;
    /* Board-exclusive touch pins: no DAC/op amp may load the electrodes. */
    AMPCON1L = 0u;
    DAC1CONL = 0u;
    DAC2CONL = 0u;
    DAC3CONL = 0u;
    _PTG0IP = 4u;
    _PTG0IF = 0u;
    result = qtm_cvd_init_acquisition_module(&acquisition);
    initialized = true; /* Deinit also covers partially initialized errors. */
    if (result != TOUCH_SUCCESS) return fail(MCU_HAL_EIO);
    for (i = 0u; i < CK_TOUCH_NODE_COUNT; ++i)
        ck_touch_observed_pin_map[i] = qtm_cvd_get_port_pin_map(analog_channels[i]);
    ck_touch_observed_pin_map[CK_TOUCH_NODE_COUNT] = qtm_cvd_get_port_pin_map(2u);
    ck_touch_observed_pin_map[CK_TOUCH_NODE_COUNT + 1u] = qtm_cvd_get_port_pin_map(10u);
    result = qtm_cvd_qtlib_assign_signal_memory(signals);
    if (result != TOUCH_SUCCESS) return fail(MCU_HAL_EIO);
    for (i = 0u; i < CK_TOUCH_NODE_COUNT; ++i) {
        key_config[i].channel_threshold = CK_TOUCH_THRESHOLD;
        key_config[i].channel_hysteresis = HYST_25;
        key_config[i].channel_aks_group = NO_AKS_GROUP;
        if (qtm_enable_sensor_node(&acquisition, i) != TOUCH_SUCCESS ||
            qtm_calibrate_sensor_node(&acquisition, i) != TOUCH_SUCCESS ||
            qtm_init_sensor_key(&key_control, i, &nodes[i]) != TOUCH_SUCCESS)
            return fail(MCU_HAL_EIO);
    }
#if CK_TOUCH_SCROLLER_COUNT > 0
    if (qtm_init_scroller_module(&scroller_control) != TOUCH_SUCCESS)
        return fail(MCU_HAL_EIO);
#endif
    if (qtm_update_acq_freq_delay(FREQ_SEL_0, 1u) != TOUCH_SUCCESS)
        return fail(MCU_HAL_EIO);
    if (mcu_hal_time_now(&timer_epoch) != MCU_HAL_OK) return fail(MCU_HAL_ESTATE);
    scan_epoch = timer_epoch - CK_TOUCH_SCAN_US;
    memset(&caps, 0, sizeof(caps));
    caps.features = MCU_HAL_TOUCH_CAP_BUTTONS | MCU_HAL_TOUCH_CAP_RAW;
    caps.sensor_mask = (UINT32_C(1) << CK_TOUCH_NODE_COUNT) - 1u;
    caps.button_mask = 3u;
    caps.scroller_count = CK_TOUCH_SCROLLER_COUNT;
#if CK_TOUCH_SCROLLER_COUNT > 0
    caps.features |= MCU_HAL_TOUCH_CAP_SLIDER;
    caps.scrollers[0].kind = MCU_HAL_TOUCH_SLIDER;
    caps.scrollers[0].sensor_mask = 0x1cu;
    caps.scrollers[0].position_bits = 8u;
#endif
#if CK_TOUCH_SCROLLER_COUNT > 1
    caps.features |= MCU_HAL_TOUCH_CAP_WHEEL;
    caps.scrollers[1].kind = MCU_HAL_TOUCH_WHEEL;
    caps.scrollers[1].sensor_mask = 0xe0u;
    caps.scrollers[1].position_bits = 8u;
#endif
    failure = mcu_hal_touch_bind(&touch, &caps, &ops, NULL, CK_TOUCH_MAX_AGE_US);
    if (failure != MCU_HAL_OK) return fail(failure);
    _PTG0IE = 1u;
    *provider = &touch;
    return MCU_HAL_OK;
}

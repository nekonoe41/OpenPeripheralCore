/* Test doubles model the vendor ABI, never a touch sensing algorithm. */
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "xc.h"
#include "ck_touch_provider.h"
#include "ck_touch_clock.h"
#include "qtm_acq_dspic33c_ptg_0x004d_api.h"
#include "qtm_touch_key_0x0002_api.h"
#include "qtm_scroller_0x000b_api.h"

struct adc_bits ADCON1Lbits;
struct ptg_bits PTGCSTbits;
struct dma_bits DMACH1bits, DMACH2bits, DMACH3bits;
struct ccp_bits CCP3CON1Lbits, CCP4CON1Lbits;
uint16_t AMPCON1L, DAC1CONL, DAC2CONL, DAC3CONL;
uint16_t TRISA, TRISB, TRISC, TRISD;
uint16_t _PTG0IE, _PTG0IF, _PTG0IP, _ADC1MD, _PTGMD, _CCP3MD, _CCP4MD;
static mcu_hal_tick_t ticks;
static bool clock_ok = true;
static qtm_acquisition_control_t *acq;
static qtm_touch_key_control_t *key;
static qtm_scroller_control_t *scr;
static void (*completion)(void);
static unsigned starts, deinitializations, elapsed, vendor_disable_calls;
static touch_ret_t processing_result;
static bool interrupt_during_start;
static mcu_hal_tick_t processing_delay;
static mcu_hal_tick_t now(void) { return ticks; }
bool ck_touch_clock_is_ready(void) { return clock_ok; }
touch_ret_t qtm_cvd_init_acquisition_module(qtm_acquisition_control_t *p)
{
    acq = p;
    assert(p->qtm_acq_device_config->adc_clk_src_freq == 32000000UL);
    assert(p->qtm_acq_device_config->dma_transfer_delay == 3u);
    assert(p->qtm_acq_device_config->sccp_drive_delay == 7u);
    assert(p->qtm_acq_device_config->partner_adc_channel == 10u);
    return TOUCH_SUCCESS;
}
touch_ret_t qtm_cvd_qtlib_assign_signal_memory(uint32_t *p) { assert(p); return TOUCH_SUCCESS; }
uint8_t qtm_cvd_get_port_pin_map(uint8_t n) { assert(acq); return n; }
touch_ret_t qtm_enable_sensor_node(qtm_acquisition_control_t *p, uint16_t n)
{ p->qtm_acq_node_data[n].node_acq_status = NODE_ENABLED; return TOUCH_SUCCESS; }
touch_ret_t qtm_calibrate_sensor_node(qtm_acquisition_control_t *p, uint16_t n)
{ p->qtm_acq_node_data[n].node_acq_status |= NODE_CAL_REQ; return TOUCH_SUCCESS; }
touch_ret_t qtm_init_sensor_key(qtm_touch_key_control_t *p, uint8_t n, qtm_acq_node_data_t *node)
{ key = p; p->qtm_touch_key_data[n].node_data_struct_ptr = node; p->qtm_touch_key_data[n].sensor_state = QTM_KEY_STATE_CAL; return TOUCH_SUCCESS; }
touch_ret_t qtm_init_scroller_module(qtm_scroller_control_t *p) { scr = p; return TOUCH_SUCCESS; }
touch_ret_t qtm_update_acq_freq_delay(uint8_t f, uint8_t s) { assert(f == 0 && s == 1); return TOUCH_SUCCESS; }
void qtm_update_qtlib_timer(uint16_t ms) { elapsed += ms; }
touch_ret_t qtm_cvd_start_measurement_seq(qtm_acquisition_control_t *p, void (*cb)(void))
{ assert(p == acq); completion = cb; starts++; if (interrupt_during_start) cb(); return TOUCH_SUCCESS; }
touch_ret_t qtm_acquisition_process(void) { ticks += processing_delay; return processing_result; }
touch_ret_t qtm_key_sensors_process(qtm_touch_key_control_t *p) { assert(p == key); return TOUCH_SUCCESS; }
touch_ret_t qtm_scroller_process(qtm_scroller_control_t *p) { assert(p == scr); return TOUCH_SUCCESS; }
void qtm_dspic33c_touch_handler_eoc(void) { if (completion) completion(); }
void qtm_disable_touch(void) { vendor_disable_calls++; }
void qtm_cvd_de_init(void) { deinitializations++; }

static void finish(mcu_hal_touch_t *t)
{
    completion();
    assert(mcu_hal_touch_service(t) == MCU_HAL_OK);
}
static void start(mcu_hal_touch_t *t)
{
    ticks += 20000u;
    assert(mcu_hal_touch_service(t) == MCU_HAL_EBUSY);
}
int main(int argc, char **argv)
{
    mcu_hal_touch_t *t = NULL;
    mcu_hal_touch_snapshot_t snap;
    mcu_hal_touch_caps_t caps;
    mcu_hal_time_source_t time = {now, 1u};
    unsigned i;
    const char *mode = argc > 1 ? argv[1] : "state";
    assert(mcu_hal_time_bind(&time) == MCU_HAL_OK);
    assert(ck_touch_initialize(&t) == MCU_HAL_OK && t);
    assert(mcu_hal_touch_capabilities(t, &caps) == MCU_HAL_OK);
    assert(caps.sensor_mask == 255u && caps.button_mask == 3u && caps.scroller_count == 2u);
    if (!strcmp(mode, "unexpected_busy")) {
        PTGCSTbits.PTGBUSY = 1u;
        assert(mcu_hal_touch_service(t) == MCU_HAL_ESTATE && starts == 0u);
        assert(deinitializations == 1u);
        puts("CK vendor ABI unexpected busy fails without vendor wait: PASS"); return 0;
    }
    if (!strcmp(mode, "early_irq")) interrupt_during_start = true;
    assert(mcu_hal_touch_service(t) == MCU_HAL_EBUSY && starts == 1u);
    if (!strcmp(mode, "processing_deadline")) {
        processing_delay = 100000u;
        completion();
        assert(mcu_hal_touch_service(t) == MCU_HAL_ETIMEOUT);
        assert(mcu_hal_touch_read(t, &snap) == MCU_HAL_ETIMEOUT);
        assert(deinitializations == 1u);
        puts("CK vendor ABI postprocessing deadline: PASS"); return 0;
    }
    if (!strcmp(mode, "timeout") || !strcmp(mode, "late_completion")) {
        PTGCSTbits.PTGEN = PTGCSTbits.PTGSTRT = 1u;
        DMACH1bits.CHEN = DMACH2bits.CHEN = DMACH3bits.CHEN = 1u;
        CCP3CON1Lbits.CCPON = CCP4CON1Lbits.CCPON = ADCON1Lbits.ADON = 1u;
        TRISD = 0x1234u;
        ticks = 100000u;
        if (!strcmp(mode, "late_completion")) completion();
        assert(mcu_hal_touch_service(t) == MCU_HAL_ETIMEOUT);
        assert(deinitializations == 1u && _PTG0IE == 0u);
        assert(!PTGCSTbits.PTGEN && !CCP3CON1Lbits.CCPON &&
               !CCP4CON1Lbits.CCPON && !ADCON1Lbits.ADON);
        assert(!PTGCSTbits.PTGSTRT && !DMACH1bits.CHEN &&
               !DMACH2bits.CHEN && !DMACH3bits.CHEN && vendor_disable_calls == 0u);
        assert(TRISD == (uint16_t)(0x1234u | 0x0c00u));
        assert(mcu_hal_touch_read(t, &snap) == MCU_HAL_ETIMEOUT);
        puts("CK vendor ABI acquisition deadline/late completion: PASS"); return 0;
    }
    if (!strcmp(mode, "early_irq")) {
        assert(mcu_hal_touch_service(t) == MCU_HAL_OK);
        assert(mcu_hal_touch_read(t, &snap) == MCU_HAL_OK);
        assert(snap.frame.calibrating_sensors == 255u);
        puts("CK vendor ABI immediate ISR completion: PASS"); return 0;
    }
    finish(t);
    assert(mcu_hal_touch_read(t, &snap) == MCU_HAL_OK);
    assert(snap.frame.calibrating_sensors == 255u && snap.frame.valid_sensors == 0u);
    if (!strcmp(mode, "scroller_reburst")) {
        scr->qtm_scroller_group_data->scroller_group_status = SCROLLER_REBURST;
        start(t); finish(t);
        assert(key->qtm_touch_key_group_data->qtm_keys_status == 0u);
        assert(mcu_hal_touch_service(t) == MCU_HAL_EBUSY && starts == 3u);
        puts("CK vendor ABI scroller-only reburst: PASS"); return 0;
    }
    for (i = 0; i < 8; i++) {
        acq->qtm_acq_node_data[i].node_acq_status = NODE_ENABLED;
        acq->qtm_acq_node_data[i].node_acq_signals = 1000u + i;
        key->qtm_touch_key_data[i].sensor_state = QTM_KEY_STATE_NO_DET;
        key->qtm_touch_key_data[i].channel_reference = 900u + i;
    }
    key->qtm_touch_key_data[0].sensor_state = QTM_KEY_STATE_DETECT;
    scr->qtm_scroller_data[0].scroller_status = SCROLLER_POSITION_CHANGE;
    scr->qtm_scroller_data[0].position = 123u;
    scr->qtm_scroller_data[1].scroller_status = SCROLLER_TOUCH_ACTIVE;
    scr->qtm_scroller_data[1].position = 255u;
    start(t); finish(t);
    assert(elapsed == 20u && mcu_hal_touch_read(t, &snap) == MCU_HAL_OK);
    assert(snap.frame.valid_sensors == 255u && snap.frame.buttons == 1u);
    assert(snap.frame.scrollers[0].valid && !snap.frame.scrollers[0].detected && !snap.frame.scrollers[0].position);
    assert(snap.frame.scrollers[1].detected && snap.frame.scrollers[1].position == 255u);
    assert(snap.frame.signal[7] == 1007u && snap.frame.reference[7] == 907u);
    acq->qtm_acq_node_data[5].node_acq_status |= NODE_CAL_ERROR;
    start(t); finish(t);
    assert(mcu_hal_touch_read(t, &snap) == MCU_HAL_OK);
    assert(snap.frame.fault_sensors == 32u && !snap.frame.scrollers[1].valid && !snap.frame.scrollers[1].position);
    processing_result = TOUCH_INVALID_LIB_STATE;
    start(t); completion();
    assert(mcu_hal_touch_service(t) == MCU_HAL_EIO && deinitializations == 1u);
    memset(&snap, 0x55, sizeof(snap));
    assert(mcu_hal_touch_read(t, &snap) == MCU_HAL_EIO && !snap.frame.buttons);
    puts("CK vendor ABI calibration/contact/fault conversion: PASS");
    return 0;
}

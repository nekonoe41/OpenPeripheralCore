#!/usr/bin/env python3
"""Host semantic tests of AK orchestration using official API headers.

Vendor functions are deterministic test doubles, never a sensing algorithm or
hardware claim. The actual target build separately links the official archives.
Run after prepare_touch_vendor.py, or set TOUCH_VENDOR_ROOT to its package root.
"""
from __future__ import annotations

import argparse
import os
from pathlib import Path
import subprocess

ROOT = Path(__file__).resolve().parents[1]
TEST = r'''
#include <assert.h>
#include <stdio.h>
#include "ak_touch_provider.c"

static mcu_hal_tick_t tick;
static bool hw, irq;
static unsigned starts, stops, deinitializations, timer_ms;
static touch_ret_t injected = TOUCH_SUCCESS;
static mcu_hal_status_t hardware_health = MCU_HAL_OK;
static void (*callback)(void);
static mcu_hal_tick_t now(void) { return tick; }
mcu_hal_status_t ak_touch_hardware_start(void) { assert(!hw); hw = irq = true; return MCU_HAL_OK; }
mcu_hal_status_t ak_touch_hardware_check(void) { assert(hw && irq); return hardware_health; }
void ak_touch_hardware_quiesce(void) { irq = false; }
void ak_touch_hardware_stop(void) { hw = irq = false; ++stops; }
void qtm_disable_touch(void) { assert(!irq); }
void qtm_itc_de_init(void) { assert(hw && !irq); ++deinitializations; }
touch_ret_t qtm_itc_init_acquisition_module(qtm_acquisition_control_t *a)
{
    assert(hw && a == &acquisition);
    assert(a->qtm_acq_device_config->device_id == DSPIC33_AK512MPS);
    assert(a->qtm_acq_device_config->adc_clk_src_freq == 320000000u);
    assert(a->qtm_acq_node_group_config->num_sensor_nodes == AK_TOUCH_SENSOR_COUNT);
    assert(a->qtm_acq_node_group_config->acq_sensor_type == NODE_SELFCAP_SHIELD);
    return injected;
}
touch_ret_t qtm_itc_qtlib_assign_signal_memory(uint32_t *p) { assert(p == raw); return TOUCH_SUCCESS; }
touch_ret_t qtm_update_acq_freq_delay(uint8_t n) { assert(n == 1u); return TOUCH_SUCCESS; }
touch_ret_t qtm_enable_sensor_node(qtm_acquisition_control_t *a, uint16_t n)
{ a->qtm_acq_node_data[n].node_acq_status = NODE_ENABLED; return TOUCH_SUCCESS; }
touch_ret_t qtm_calibrate_sensor_node(qtm_acquisition_control_t *a, uint16_t n)
{ a->qtm_acq_node_data[n].node_acq_status |= NODE_CAL_REQ; return TOUCH_SUCCESS; }
touch_ret_t qtm_init_sensor_key(qtm_touch_key_control_t *k, uint8_t n, qtm_acq_node_data_t *p)
{ k->qtm_touch_key_data[n].node_data_struct_ptr = p; keys[n].sensor_state = QTM_KEY_STATE_INIT; return TOUCH_SUCCESS; }
touch_ret_t qtm_init_scroller_module(qtm_scroller_control_t *s)
{ assert(s->qtm_scroller_group_config->num_scrollers == AK_TOUCH_SCROLLER_COUNT); return TOUCH_SUCCESS; }
touch_ret_t qtm_itc_start_measurement_seq(qtm_acquisition_control_t *a, void (*done)(void))
{ assert(hw && irq && a == &acquisition); callback = done; ++starts; return injected; }
touch_ret_t qtm_acquisition_process(void) { return injected; }
touch_ret_t qtm_key_sensors_process(qtm_touch_key_control_t *k)
{ assert(k == &key_control); return injected; }
touch_ret_t qtm_scroller_process(qtm_scroller_control_t *s)
{ assert(s == &scroller_control); return injected; }
void qtm_update_qtlib_timer(uint16_t ms) { timer_ms += ms; }

static void acquire(void)
{
    unsigned before = starts;
    tick += AK_TOUCH_SCAN_TICKS;
    assert(mcu_hal_touch_service(&ak_touch_provider) == MCU_HAL_EBUSY);
    assert(starts == before + 1u && in_flight && callback);
}
static void valid_nodes(void)
{
    unsigned i;
    for (i = 0; i < AK_TOUCH_SENSOR_COUNT; ++i) {
        nodes[i].node_acq_status = NODE_ENABLED;
        nodes[i].node_acq_signals = (uint16_t)(2000u + i);
        keys[i].channel_reference = (uint16_t)(1900u + i);
        keys[i].sensor_state = QTM_KEY_STATE_NO_DET;
    }
}
static mcu_hal_touch_snapshot_t publish(void)
{
    mcu_hal_touch_snapshot_t result;
    callback();
    assert(mcu_hal_touch_service(&ak_touch_provider) == MCU_HAL_OK);
    assert(mcu_hal_touch_read(&ak_touch_provider, &result) == MCU_HAL_OK);
    return result;
}
int main(void)
{
    mcu_hal_time_source_t time = {now, 2u};
    mcu_hal_touch_snapshot_t out;
    unsigned i;
    const unsigned cvd[] = {23, 2, 8, 11, 1, 3, 4, 5};
    assert(mcu_hal_time_bind(&time) == MCU_HAL_OK);
    assert(ak_touch_provider_initialize() == MCU_HAL_OK);
    assert(ak_touch_provider_initialize() == MCU_HAL_EBUSY);
    assert(mcu_hal_touch_read(&ak_touch_provider, &out) == MCU_HAL_EBUSY);
    for (i = 0; i < AK_TOUCH_SENSOR_COUNT; ++i) {
        assert(node_config[i].node_xmask == X(6));
        assert(node_config[i].node_ymask == Y(cvd[i]));
    }
    acquire();
    out = publish();
    assert(out.generation == 1u && out.frame.calibrating_sensors == AK_TOUCH_SENSOR_MASK);
    assert(!out.frame.valid_sensors && !out.frame.buttons);
    acquire(); valid_nodes();
    keys[0].sensor_state = QTM_KEY_STATE_DETECT;
    keys[1].sensor_state = QTM_KEY_STATE_FILT_OUT;
    for (i = 0; i < caps.scroller_count; ++i) {
        scrollers[i].scroller_status = SCROLLER_TOUCH_ACTIVE;
        scrollers[i].position = i ? 255u : 128u;
    }
    out = publish();
    assert(out.frame.valid_sensors == AK_TOUCH_SENSOR_MASK && out.frame.buttons == 3u);
    assert(out.frame.signal[0] == 2000u && out.frame.reference[0] == 1900u);
    for (i = 0; i < caps.scroller_count; ++i)
        assert(out.frame.scrollers[i].valid && out.frame.scrollers[i].detected);
    /* A position-change/reburst flag alone is not contact; clear stale positions. */
    acquire(); valid_nodes();
    for (i = 0; i < caps.scroller_count; ++i)
        scrollers[i].scroller_status = SCROLLER_POSITION_CHANGE | SCROLLER_REBURST;
    out = publish();
    assert(!out.frame.buttons);
    for (i = 0; i < caps.scroller_count; ++i)
        assert(out.frame.scrollers[i].valid && !out.frame.scrollers[i].detected &&
               !out.frame.scrollers[i].position);
    acquire(); valid_nodes();
    nodes[0].node_acq_status |= NODE_CAL_ERROR;
    keys[1].sensor_state = QTM_KEY_STATE_CAL;
#if AK_TOUCH_STAGE >= 2
    keys[2].sensor_state = QTM_KEY_STATE_SUSPEND;
#endif
    out = publish();
    assert((out.frame.fault_sensors & 1u) && (out.frame.calibrating_sensors & 2u));
    assert(!out.frame.buttons && !out.frame.signal[0] && !out.frame.reference[1]);
#if AK_TOUCH_STAGE >= 2
    assert(!out.frame.scrollers[0].valid && !out.frame.scrollers[0].position);
#endif
    tick += AK_TOUCH_MAX_AGE;
    memset(&out, 0xff, sizeof(out));
    assert(mcu_hal_touch_read(&ak_touch_provider, &out) == MCU_HAL_ETIMEOUT);
    assert(!out.generation && !out.frame.valid_sensors);
    acquire();
    tick += AK_TOUCH_ACQUIRE_TIMEOUT;
    assert(mcu_hal_touch_service(&ak_touch_provider) == MCU_HAL_ETIMEOUT);
    assert(!hw && !in_flight && deinitializations == 1u);
    assert(mcu_hal_touch_read(&ak_touch_provider, &out) == MCU_HAL_ETIMEOUT);
    mcu_hal_touch_unbind(&ak_touch_provider);
    /* Even a completion callback observed exactly at the deadline is late. */
    assert(ak_touch_provider_initialize() == MCU_HAL_OK);
    acquire(); valid_nodes(); tick += AK_TOUCH_ACQUIRE_TIMEOUT; callback();
    assert(mcu_hal_touch_service(&ak_touch_provider) == MCU_HAL_ETIMEOUT);
    assert(mcu_hal_touch_read(&ak_touch_provider, &out) == MCU_HAL_ETIMEOUT);
    assert(!out.generation && !out.frame.valid_sensors && !hw);
    mcu_hal_touch_unbind(&ak_touch_provider);
    /* Full reinitialization resets vendor state and generations, including wrap. */
    tick = UINT32_MAX - 499u;
    assert(ak_touch_provider_initialize() == MCU_HAL_OK);
    acquire(); valid_nodes(); out = publish();
    assert(out.generation == 1u && out.frame.valid_sensors == AK_TOUCH_SENSOR_MASK);
    assert(timer_ms > 0u);
    acquire(); injected = TOUCH_ACQ_INCOMPLETE; callback();
    assert(mcu_hal_touch_service(&ak_touch_provider) == MCU_HAL_ESTATE);
    assert(mcu_hal_touch_read(&ak_touch_provider, &out) == MCU_HAL_ESTATE);
    assert(!out.generation && !hw);
    mcu_hal_touch_unbind(&ak_touch_provider);
    injected = TOUCH_INVALID_INPUT_PARAM;
    assert(ak_touch_provider_initialize() == MCU_HAL_EINVAL);
    assert(!ak_touch_provider.bound && !hw);
    injected = TOUCH_SUCCESS;
    assert(ak_touch_provider_initialize() == MCU_HAL_OK);
    injected = TOUCH_ACQ_INCOMPLETE;
    assert(mcu_hal_touch_service(&ak_touch_provider) == MCU_HAL_ESTATE);
    assert(!hw && !in_flight);
    mcu_hal_touch_unbind(&ak_touch_provider);
    injected = TOUCH_SUCCESS;
    assert(ak_touch_provider_initialize() == MCU_HAL_OK);
    hardware_health = MCU_HAL_ESTATE;
    assert(mcu_hal_touch_service(&ak_touch_provider) == MCU_HAL_ESTATE);
    assert(!hw && !in_flight);
    mcu_hal_touch_unbind(&ak_touch_provider);
    mcu_hal_time_unbind();
    printf("AK stage %u orchestration semantics PASS (test doubles; no HIL)\n", AK_TOUCH_STAGE);
    return 0;
}
'''


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--vendor-root", type=Path, default=Path(os.environ.get(
        "TOUCH_VENDOR_ROOT", ROOT / "build/vendor/touch-4.4.0/package")))
    parser.add_argument("--sanitize", action="store_true", help="enable host ASan and UBSan")
    args = parser.parse_args()
    api = args.vendor_root.resolve() / "output/files/api/dspic"
    if not (api / "features/acq/qtm_acq_dspic33a_0x0051_api.h").is_file():
        parser.error("official Touch 4.4.0 headers missing; prepare external vendor inputs first")
    out = ROOT / "build/tests/ak-touch-provider"
    out.mkdir(parents=True, exist_ok=True)
    source = out / "test.c"
    source.write_text(TEST)
    for stage in (1, 2, 3):
        command = [os.environ.get("CC", "cc"), "-std=c99", "-O1", "-Wall", "-Wextra",
                   "-Werror", "-fsanitize=address,undefined" if args.sanitize else "-fsanitize=undefined", "-D__dsPIC33AK512MPS506__",
                   f"-DAK_TOUCH_STAGE={stage}"]
        for directory in (ROOT / "include", ROOT / "targets/dspic33ak512mps506",
                          api / "common", api / "features/acq", api / "features/scroller"):
            command += ["-I", str(directory)]
        executable = out / f"stage-{stage}"
        command += [str(source), str(ROOT / "src/core/touch.c"),
                    str(ROOT / "src/core/time.c"), "-o", str(executable)]
        subprocess.run(command, check=True, cwd=ROOT)
        subprocess.run([str(executable)], check=True, cwd=ROOT)


if __name__ == "__main__":
    main()

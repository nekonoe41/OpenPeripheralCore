/* Common touch and SPI snapshot contracts; injected provider, no sensing/HIL. */
#include "port_extender.h"
#include "pe_spi_transport.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static mcu_hal_tick_t ticks;
static mcu_hal_status_t provider_result;
static mcu_hal_touch_frame_t provider_frame;
static unsigned cancels, polls;
static mcu_hal_tick_t provider_cost;
static mcu_hal_tick_t clock_now(void) { return ticks; }
static mcu_hal_status_t poll_frame(void *context, mcu_hal_touch_frame_t *frame)
{
    assert(context == &provider_frame); ++polls; ticks += provider_cost;
    *frame = provider_frame; return provider_result;
}
static void cancel_frame(void *context) { assert(context == &provider_frame); ++cancels; }

mcu_hal_status_t mcu_hal_gpio_configure(mcu_hal_gpio_t p, const mcu_hal_gpio_config_t *c)
{ (void)p; (void)c; return MCU_HAL_ENOTSUP; }
mcu_hal_status_t mcu_hal_gpio_write(mcu_hal_gpio_t p, bool v)
{ (void)p; (void)v; return MCU_HAL_ENOTSUP; }
mcu_hal_status_t mcu_hal_gpio_read(mcu_hal_gpio_t p, bool *v)
{ (void)p; (void)v; return MCU_HAL_ENOTSUP; }
mcu_hal_status_t mcu_hal_pwm_open(uint8_t i, uint8_t c, const mcu_hal_pwm_config_t *cfg, mcu_hal_pwm_actual_t *a)
{ (void)i; (void)c; (void)cfg; (void)a; return MCU_HAL_ENOTSUP; }
mcu_hal_status_t mcu_hal_pwm_set_duty(uint8_t i, uint8_t c, uint32_t d, mcu_hal_pwm_actual_t *a)
{ (void)i; (void)c; (void)d; (void)a; return MCU_HAL_ENOTSUP; }
mcu_hal_status_t mcu_hal_pwm_start(uint8_t i, uint8_t c)
{ (void)i; (void)c; return MCU_HAL_ENOTSUP; }
mcu_hal_status_t mcu_hal_pwm_stop(uint8_t i, uint8_t c)
{ (void)i; (void)c; return MCU_HAL_ENOTSUP; }
mcu_hal_status_t mcu_hal_adc_open(uint8_t i, const mcu_hal_adc_config_t *c)
{ (void)i; (void)c; return MCU_HAL_ENOTSUP; }
mcu_hal_status_t mcu_hal_adc_read_raw(uint8_t i, uint8_t c, uint16_t *v)
{ (void)i; (void)c; (void)v; return MCU_HAL_ENOTSUP; }

static mcu_hal_touch_caps_t capabilities(void)
{
    mcu_hal_touch_caps_t c = {0};
    c.features = MCU_HAL_TOUCH_CAP_BUTTONS | MCU_HAL_TOUCH_CAP_SLIDER |
                 MCU_HAL_TOUCH_CAP_WHEEL | MCU_HAL_TOUCH_CAP_RAW;
    c.sensor_mask = 255; c.button_mask = 3; c.scroller_count = 2;
    c.scrollers[0].kind = MCU_HAL_TOUCH_SLIDER;
    c.scrollers[0].sensor_mask = 28; c.scrollers[0].position_bits = 8;
    c.scrollers[1].kind = MCU_HAL_TOUCH_WHEEL;
    c.scrollers[1].sensor_mask = 224; c.scrollers[1].position_bits = 16;
    return c;
}

static void fixture(mcu_hal_touch_t *t)
{
    mcu_hal_time_source_t source = {clock_now, 1000};
    mcu_hal_touch_caps_t caps = capabilities();
    mcu_hal_touch_ops_t ops = {poll_frame, cancel_frame};
    memset(t, 0, sizeof(*t)); memset(&provider_frame, 0, sizeof(provider_frame));
    ticks = provider_cost = 0; cancels = polls = 0; provider_result = MCU_HAL_EBUSY;
    mcu_hal_time_unbind(); assert(mcu_hal_time_bind(&source) == MCU_HAL_OK);
    assert(mcu_hal_touch_bind(t, &caps, &ops, &provider_frame, 100) == MCU_HAL_OK);
}

static void test_validation(void)
{
    mcu_hal_touch_t t = {0}; mcu_hal_touch_caps_t caps = capabilities(), out;
    mcu_hal_touch_ops_t ops = {poll_frame, cancel_frame};
    fixture(&t);
    assert(mcu_hal_touch_bind(&t, &caps, &ops, &provider_frame, 100) == MCU_HAL_EBUSY);
    mcu_hal_touch_unbind(&t); assert(cancels == 1);
    assert(mcu_hal_touch_capabilities(&t, &out) == MCU_HAL_ESTATE);
    assert(out.features == 0);
    caps.scrollers[1].sensor_mask = caps.scrollers[0].sensor_mask;
    assert(mcu_hal_touch_bind(&t, &caps, &ops, &provider_frame, 100) == MCU_HAL_EINVAL);
    caps = capabilities(); caps.features &= ~MCU_HAL_TOUCH_CAP_WHEEL;
    assert(mcu_hal_touch_bind(&t, &caps, &ops, &provider_frame, 100) == MCU_HAL_EINVAL);
    caps = capabilities(); caps.scrollers[0].position_bits = 17;
    assert(mcu_hal_touch_bind(&t, &caps, &ops, &provider_frame, 100) == MCU_HAL_EINVAL);
    caps = capabilities(); caps.scroller_count = MCU_HAL_TOUCH_MAX_SCROLLERS + 1;
    assert(mcu_hal_touch_bind(&t, &caps, &ops, &provider_frame, 100) == MCU_HAL_EINVAL);
    caps = capabilities(); caps.button_mask = 257;
    assert(mcu_hal_touch_bind(&t, &caps, &ops, &provider_frame, 100) == MCU_HAL_EINVAL);
    caps = capabilities(); mcu_hal_time_unbind();
    assert(mcu_hal_touch_bind(&t, &caps, &ops, &provider_frame, 100) == MCU_HAL_ESTATE);
}

static void test_freshness_and_errors(void)
{
    mcu_hal_touch_t t; mcu_hal_touch_snapshot_t sample;
    fixture(&t); memset(&sample, 0xff, sizeof(sample));
    assert(mcu_hal_touch_read(&t, &sample) == MCU_HAL_EBUSY);
    assert(sample.frame.buttons == 0 && sample.generation == 0);
    ticks = UINT32_MAX - 50;
    provider_result = MCU_HAL_OK; provider_frame.valid_sensors = 255; provider_frame.buttons = 1;
    assert(mcu_hal_touch_service(&t) == MCU_HAL_OK);
    provider_result = MCU_HAL_EBUSY; ticks = 48;
    assert(mcu_hal_touch_read(&t, &sample) == MCU_HAL_OK && sample.frame.buttons == 1);
    assert(mcu_hal_touch_service(&t) == MCU_HAL_EBUSY);
    ticks = 49; assert(mcu_hal_touch_read(&t, &sample) == MCU_HAL_ETIMEOUT);
    assert(mcu_hal_touch_service(&t) == MCU_HAL_EBUSY);
    ticks = UINT32_MAX - 50; /* Full tick wrap cannot resurrect stale buttons. */
    assert(mcu_hal_touch_read(&t, &sample) == MCU_HAL_ETIMEOUT);
    provider_result = MCU_HAL_ENACK;
    assert(mcu_hal_touch_service(&t) == MCU_HAL_ENACK);
    assert(mcu_hal_touch_read(&t, &sample) == MCU_HAL_ENACK && sample.frame.buttons == 0);
    provider_result = MCU_HAL_EBUSY; assert(mcu_hal_touch_service(&t) == MCU_HAL_EBUSY);
    assert(mcu_hal_touch_read(&t, &sample) == MCU_HAL_ENACK);
    provider_result = MCU_HAL_OK; provider_frame.buttons = 0;
    assert(mcu_hal_touch_service(&t) == MCU_HAL_OK);
    assert(mcu_hal_touch_read(&t, &sample) == MCU_HAL_OK && sample.generation == 2);
    provider_frame.buttons = 256;
    assert(mcu_hal_touch_service(&t) == MCU_HAL_EIO);
    provider_frame.buttons = 0; provider_frame.scrollers[0].valid = true;
    provider_frame.scrollers[0].detected = true; provider_frame.scrollers[0].position = 256;
    assert(mcu_hal_touch_service(&t) == MCU_HAL_EIO);
    provider_frame.scrollers[0].position = 255; provider_frame.scrollers[1].valid = true;
    provider_frame.scrollers[1].detected = true; provider_frame.scrollers[1].position = 65535;
    assert(mcu_hal_touch_service(&t) == MCU_HAL_OK);
    provider_frame.calibrating_sensors = 1;
    assert(mcu_hal_touch_service(&t) == MCU_HAL_EIO);
    provider_frame.valid_sensors = 254;
    assert(mcu_hal_touch_service(&t) == MCU_HAL_OK);
    mcu_hal_time_unbind();
    assert(mcu_hal_touch_read(&t, &sample) == MCU_HAL_ESTATE);
    assert(mcu_hal_touch_service(&t) == MCU_HAL_ESTATE);
    mcu_hal_touch_unbind(&t); assert(cancels == 1);
}

static void send(pe_t *pe, uint8_t op, uint32_t sequence, uint32_t arg)
{
    uint8_t frame[PE_FRAME_SIZE];
    pe_make_request(frame, op, 42, sequence, arg);
    pe_spi_submit_frame(pe, frame, sizeof(frame));
}

static void apply(pe_t *pe, uint8_t op, uint32_t sequence, uint32_t arg)
{
    send(pe, op, sequence, arg);
    assert(pe->result.phase == PE_ACCEPTED && pe->pending);
    pe_service(pe); assert(pe->result.phase == PE_APPLIED);
}

static void test_wire_snapshots(void)
{
    mcu_hal_touch_t t; pe_t pe; pe_profile_t profile = {0};
    uint8_t before[PE_FRAME_SIZE], after[PE_FRAME_SIZE]; unsigned prior;
    fixture(&t); profile.capabilities = PE_CAP_TOUCH; profile.lease_ticks = 1000; profile.touch = &t;
    assert(pe_init(&pe, &profile, 42) == MCU_HAL_OK);
    pe_spi_snapshot_reply(&pe, before); assert(pe_read_u32(before + 24) == PE_CAP_TOUCH);
    apply(&pe, PE_TOUCH_CAPS, 1, 0); assert(pe.result.data[0] == 15 && pe.result.data[3] == 2);
    apply(&pe, PE_TOUCH_CAPS, 2, 1); assert(pe.result.data[1] == MCU_HAL_TOUCH_SLIDER);
    apply(&pe, PE_TOUCH_CAPS, 3, 2); assert(pe.result.data[3] == 16);
    send(&pe, PE_TOUCH_CAPS, 4, 3); pe_spi_snapshot_reply(&pe, after);
    assert(after[4] == PE_RANGE && pe.accepted_sequence == 3);
    send(&pe, PE_TOUCH_SAMPLE, 4, 0); pe_service(&pe);
    assert(pe.result.status == PE_BUSY && pe.result.phase == PE_FAILED && !pe.faulted);
    provider_result = MCU_HAL_OK; provider_frame.valid_sensors = 255; provider_frame.buttons = 2;
    provider_frame.scrollers[0].valid = true; provider_frame.scrollers[0].detected = true;
    provider_frame.scrollers[0].position = 127; provider_frame.signal[0] = 1100;
    provider_frame.reference[0] = 1000;
    apply(&pe, PE_TOUCH_SAMPLE, 5, 0); assert(pe.result.data[1] == 2);
    pe_spi_snapshot_reply(&pe, before); prior = polls;
    send(&pe, PE_TOUCH_SAMPLE, 5, 0); pe_spi_snapshot_reply(&pe, after);
    assert(!memcmp(before, after, sizeof(before)) && polls == prior);
    provider_frame.buttons = 0; provider_frame.scrollers[0].position = 200;
    apply(&pe, PE_TOUCH_SCROLLER, 6, 0); assert(pe.result.data[3] == 127);
    apply(&pe, PE_TOUCH_RAW, 7, 0); assert(pe.result.data[2] == 1100 && pe.result.data[3] == 1000);
    apply(&pe, PE_TOUCH_MASKS, 8, 0); assert(pe.result.data[1] == 255);
    provider_result = MCU_HAL_EBUSY; ticks = 100;
    send(&pe, PE_TOUCH_SAMPLE, 9, 0); pe_service(&pe);
    assert(pe.result.status == PE_TOUCH_STALE && !pe.touch_latched && !pe.faulted);
    send(&pe, PE_TOUCH_SCROLLER, 10, 0); pe_service(&pe);
    assert(pe.result.status == PE_BUSY && pe.result.phase == PE_FAILED);
    apply(&pe, PE_ARM, 11, 0); assert(pe.armed && pe.activity == 100);
    provider_cost = 1000;
    send(&pe, PE_TOUCH_CAPS, 12, 0); pe_service(&pe);
    assert(!pe.armed && pe.health == PE_EXPIRED && pe.result.status == PE_EXPIRED);
    mcu_hal_touch_unbind(&t);
}


static bool physical_cs;
static bool hw_selected(void *context) { (void)context; return physical_cs; }
static bool hw_rx_ready(void *context) { (void)context; return false; }
static bool hw_tx_ready(void *context) { (void)context; return true; }
static uint8_t hw_read(void *context) { (void)context; return 0; }
static void hw_write(void *context, uint8_t value) { (void)context; (void)value; }
static uint32_t hw_faults(void *context) { (void)context; return 0; }
static mcu_hal_status_t hw_restart(void *context) { (void)context; return MCU_HAL_OK; }
static void hw_stop(void *context) { (void)context; }
static void hw_ready(void *context, bool ready) { (void)context; (void)ready; }

static void test_transport_progresses_inputs_without_commands(void)
{
    mcu_hal_touch_t touch; pe_t pe; pe_profile_t profile = {0};
    pe_spi_transport_t transport;
    pe_spi_hw_t hw = {0}; unsigned i;
    fixture(&touch); profile.capabilities = PE_CAP_TOUCH; profile.touch = &touch;
    profile.lease_ticks = 1000;
    assert(pe_init(&pe, &profile, 42) == MCU_HAL_OK);
    hw.selected = hw_selected; hw.rx_ready = hw_rx_ready; hw.read_byte = hw_read;
    hw.tx_ready = hw_tx_ready; hw.write_byte = hw_write; hw.faults = hw_faults;
    hw.restart = hw_restart; hw.stop = hw_stop; hw.set_ready = hw_ready;
    physical_cs = false;
    assert(pe_spi_transport_init(&transport, &pe, &hw) == MCU_HAL_OK);
    for (i = 0; i < 10; ++i) { ++ticks; pe_spi_transport_poll(&transport); }
    assert(polls == 10 && !pe.pending && pe.accepted_sequence == 0);
    physical_cs = true;
    for (i = 0; i < 384; ++i) { ++ticks; pe_spi_transport_poll(&transport); }
    assert(polls == 394 && transport.selected && !pe.pending);
    physical_cs = false;
    pe_spi_transport_poll(&transport);
    assert(transport.rejected_frames == 1); /* Deliberately no clocked data. */
    mcu_hal_touch_unbind(&touch);
}

int main(void)
{
    test_validation(); test_freshness_and_errors(); test_wire_snapshots();
    test_transport_progresses_inputs_without_commands();
    puts("Touch core + immutable SPI button/slider/wheel snapshots PASS (provider model, not HIL)");
    return 0;
}

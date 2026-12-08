/* Independent composition checks: touch, sessions, output leases and SPI CS. */
#include "port_extender.h"
#include "pe_spi_transport.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static mcu_hal_tick_t tick, poll_cost;
static unsigned polls, writes;
static bool output, cs;
static mcu_hal_status_t acquisition;
static mcu_hal_touch_frame_t input;
static mcu_hal_tick_t now(void) { return tick; }
static mcu_hal_status_t acquire(void *context, mcu_hal_touch_frame_t *frame)
{ (void)context; ++polls; tick += poll_cost; *frame = input; return acquisition; }
static void cancel(void *context) { (void)context; }

mcu_hal_status_t mcu_hal_gpio_configure(mcu_hal_gpio_t p, const mcu_hal_gpio_config_t *c)
{ (void)p; output = c->initial_level; return MCU_HAL_OK; }
mcu_hal_status_t mcu_hal_gpio_write(mcu_hal_gpio_t p, bool v)
{ (void)p; ++writes; output = v; return MCU_HAL_OK; }
mcu_hal_status_t mcu_hal_gpio_read(mcu_hal_gpio_t p, bool *v)
{ (void)p; *v = output; return MCU_HAL_OK; }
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

static void send(pe_t *pe, uint8_t opcode, uint32_t session, uint32_t sequence, uint32_t arg)
{
    uint8_t frame[PE_FRAME_SIZE];
    pe_make_request(frame, opcode, session, sequence, arg);
    pe_spi_submit_frame(pe, frame, sizeof(frame));
}
static void apply(pe_t *pe, uint8_t opcode, uint32_t sequence, uint32_t arg)
{
    send(pe, opcode, 42, sequence, arg);
    assert(pe->pending);
    pe_service(pe);
    assert(pe->result.phase == PE_APPLIED && pe->result.status == PE_OK);
}
static void fixture(pe_t *pe, mcu_hal_touch_t *touch)
{
    const mcu_hal_time_source_t time = {now, 1000};
    const mcu_hal_touch_ops_t ops = {acquire, cancel};
    mcu_hal_touch_caps_t caps = {0};
    pe_profile_t profile = {0};
    memset(touch, 0, sizeof(*touch)); memset(&input, 0, sizeof(input));
    tick = poll_cost = polls = writes = 0; output = cs = false;
    acquisition = MCU_HAL_OK;
    input.valid_sensors = 3; input.buttons = 1; input.signal[0] = 987; input.reference[0] = 800;
    caps.features = MCU_HAL_TOUCH_CAP_BUTTONS | MCU_HAL_TOUCH_CAP_RAW;
    caps.sensor_mask = caps.button_mask = 3;
    mcu_hal_time_unbind(); assert(mcu_hal_time_bind(&time) == MCU_HAL_OK);
    assert(mcu_hal_touch_bind(touch, &caps, &ops, NULL, 10) == MCU_HAL_OK);
    profile.capabilities = PE_CAP_GPIO | PE_CAP_TOUCH;
    profile.gpio_config.direction = MCU_HAL_GPIO_OUTPUT;
    profile.gpio_config.drive = MCU_HAL_GPIO_PUSH_PULL;
    profile.lease_ticks = 30; profile.touch = touch;
    assert(pe_init_host_session(pe, &profile) == MCU_HAL_OK);
}
static void session(pe_t *pe)
{
    send(pe, PE_SESSION, 42, 0, 0);
    assert(pe->session == 42 && pe->result.phase == PE_APPLIED);
}

static void test_session_latch_and_error_retry(void)
{
    pe_t pe; mcu_hal_touch_t touch;
    uint8_t first[PE_FRAME_SIZE], retry[PE_FRAME_SIZE];
    uint32_t generation; unsigned before;
    fixture(&pe, &touch);
    send(&pe, PE_TOUCH_SAMPLE, 42, 1, 0);
    assert(pe.next_reply[4] == PE_BAD_SESSION && !pe.pending && !pe.touch_latched);
    session(&pe);
    send(&pe, PE_TOUCH_SAMPLE, 41, 1, 0);
    assert(pe.next_reply[4] == PE_BAD_SESSION && pe.accepted_sequence == 0);
    apply(&pe, PE_TOUCH_SAMPLE, 1, 0);
    generation = pe.result.data[0]; pe_spi_snapshot_reply(&pe, first);
    input.buttons = 2; input.signal[0] = 111;
    pe_service_inputs(&pe); before = polls;
    send(&pe, PE_TOUCH_SAMPLE, 42, 1, 0); pe_spi_snapshot_reply(&pe, retry);
    assert(polls == before && !memcmp(first, retry, sizeof(first)));
    apply(&pe, PE_TOUCH_RAW, 2, 0);
    assert(pe.result.data[0] == generation && pe.result.data[2] == 987);
    acquisition = MCU_HAL_ENACK;
    send(&pe, PE_TOUCH_SAMPLE, 42, 3, 0); pe_service(&pe);
    assert(pe.result.status == PE_HAL_ERROR && pe.result.hal_status == MCU_HAL_ENACK);
    assert(!pe.touch_latched && !pe.faulted && pe.accepted_sequence == 3);
    pe_spi_snapshot_reply(&pe, first);
    acquisition = MCU_HAL_OK; pe_service_inputs(&pe); before = polls;
    send(&pe, PE_TOUCH_SAMPLE, 42, 3, 0); pe_spi_snapshot_reply(&pe, retry);
    assert(polls == before && !memcmp(first, retry, sizeof(first)));
    send(&pe, PE_TOUCH_RAW, 42, 4, 0); pe_service(&pe);
    assert(pe.result.status == PE_BUSY && pe.result.phase == PE_FAILED);
    apply(&pe, PE_TOUCH_SAMPLE, 5, 0);
    assert(pe.result.data[1] == 2 && pe.result.data[0] != generation);
    mcu_hal_touch_unbind(&touch);
}

static bool selected(void *context) { (void)context; return cs; }
static bool rx_ready(void *context) { (void)context; return false; }
static bool tx_ready(void *context) { (void)context; return true; }
static uint8_t read_byte(void *context) { (void)context; return 0; }
static void write_byte(void *context, uint8_t byte) { (void)context; (void)byte; }
static uint32_t faults(void *context) { (void)context; return 0; }
static mcu_hal_status_t restart(void *context) { (void)context; return MCU_HAL_OK; }
static void stop(void *context) { (void)context; }
static void ready(void *context, bool value) { (void)context; (void)value; }

static void test_background_touch_cost_expires_outputs_during_cs(void)
{
    pe_t pe; mcu_hal_touch_t touch; pe_spi_transport_t transport;
    pe_spi_hw_t hw = {0}; unsigned before;
    fixture(&pe, &touch); session(&pe);
    apply(&pe, PE_ARM, 1, 0); apply(&pe, PE_GPIO_WRITE, 2, 1);
    assert(output && pe.armed && pe.activity == 0);
    tick = 10; acquisition = MCU_HAL_EIO;
    send(&pe, PE_TOUCH_SAMPLE, 42, 3, 0); pe_service(&pe);
    assert(pe.result.status == PE_HAL_ERROR && pe.armed && output && !pe.faulted);
    assert(pe.activity == 0); before = writes;
    hw.selected = selected; hw.rx_ready = rx_ready; hw.tx_ready = tx_ready;
    hw.read_byte = read_byte; hw.write_byte = write_byte; hw.faults = faults;
    hw.restart = restart; hw.stop = stop; hw.set_ready = ready;
    assert(pe_spi_transport_init(&transport, &pe, &hw) == MCU_HAL_OK);
    cs = true; poll_cost = 20;
    pe_spi_transport_poll(&transport);
    assert(tick == 30 && !pe.armed && !output && writes == before + 1);
    assert(pe.health == PE_EXPIRED && !pe.faulted && transport.invalid);
    assert(pe.activity == 0 && pe.result.status == PE_HAL_ERROR); /* immutable prior failure */
    poll_cost = 0; cs = false;
    pe_spi_transport_poll(&transport);
    assert(transport.rejected_frames == 1 && !pe.pending && !output);
    mcu_hal_touch_unbind(&touch);
}
int main(void)
{
    test_session_latch_and_error_retry();
    test_background_touch_cost_expires_outputs_during_cs();
    puts("Touch integration session/retry/latch/output-lease composition PASS (host model, not HIL)");
    return 0;
}

#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "port_extender.h"

static mcu_hal_tick_t ticks;
static unsigned writes, reads, starts, stops, duties, conversions, groups;
static bool level, running;
static uint32_t duty, call_ticks;
static uint16_t adc_raw;
static mcu_hal_status_t write_status, read_status, stop_status, pwm_status, adc_status;
static mcu_hal_status_t configure_status, open_status;
static mcu_hal_gpio_config_t configured_gpio;
static mcu_hal_tick_t now(void) { return ticks; }

mcu_hal_status_t mcu_hal_gpio_configure(mcu_hal_gpio_t pin, const mcu_hal_gpio_config_t *cfg)
{
    assert(pin == 42); configured_gpio = *cfg; level = cfg->initial_level;
    return configure_status;
}
mcu_hal_status_t mcu_hal_gpio_write(mcu_hal_gpio_t pin, bool value)
{
    assert(pin == 42); ++writes; ticks += call_ticks;
    if (write_status == MCU_HAL_OK) level = value;
    return write_status;
}
mcu_hal_status_t mcu_hal_gpio_read(mcu_hal_gpio_t pin, bool *value)
{
    assert(pin == 42); ++reads; *value = level; return read_status;
}
mcu_hal_status_t mcu_hal_pwm_open(uint8_t instance, uint8_t channel,
                                  const mcu_hal_pwm_config_t *cfg, mcu_hal_pwm_actual_t *actual)
{
    assert(instance == 1 && channel == 2); duty = cfg->duty_ppm;
    memset(actual, 0, sizeof(*actual)); return open_status;
}
mcu_hal_status_t mcu_hal_pwm_set_duty(uint8_t instance, uint8_t channel,
                                      uint32_t value, mcu_hal_pwm_actual_t *actual)
{
    assert(instance == 1 && channel == 2); ++duties;
    if (pwm_status == MCU_HAL_OK) duty = value;
    actual->actual_frequency_hz = 999; actual->actual_duty_ppm = value;
    actual->period_ticks = 1000; actual->compare_ticks = value / 1000;
    return pwm_status;
}
mcu_hal_status_t mcu_hal_pwm_start(uint8_t instance, uint8_t channel)
{
    assert(instance == 1 && channel == 2); ++starts;
    if (pwm_status == MCU_HAL_OK) running = true;
    return pwm_status;
}
mcu_hal_status_t mcu_hal_pwm_stop(uint8_t instance, uint8_t channel)
{
    assert(instance == 1 && channel == 2); ++stops;
    if (stop_status == MCU_HAL_OK) running = false;
    return stop_status;
}
mcu_hal_status_t mcu_hal_adc_open(uint8_t instance, const mcu_hal_adc_config_t *cfg)
{
    assert(instance == 3 && cfg->reference_uv == 3300000); return open_status;
}
mcu_hal_status_t mcu_hal_adc_read_raw(uint8_t instance, uint8_t channel, uint16_t *raw)
{
    assert(instance == 3 && channel == 4); ++conversions; *raw = adc_raw;
    ticks += call_ticks; return adc_status;
}

static pe_profile_t profile(void)
{
    pe_profile_t p = {0};
    p.capabilities = PE_CAP_GPIO | PE_CAP_PWM | PE_CAP_ADC;
    p.lease_ticks = 100;
    p.gpio_pin = 42; p.gpio_config.direction = MCU_HAL_GPIO_OUTPUT;
    p.gpio_config.initial_level = true; /* init must use reviewed safe level instead */
    p.gpio_safe_level = false;
    p.pwm_instance = 1; p.pwm_channel = 2;
    p.pwm_config.frequency_hz = 1000; p.pwm_config.duty_ppm = 250000;
    p.pwm_config.timeout_ticks = 10; p.pwm_config.stop_state = MCU_HAL_PWM_STOP_INACTIVE;
    p.adc_instance = 3; p.adc_channel = 4; p.adc_full_scale = 4095;
    p.adc_config.reference = MCU_HAL_ADC_REF_VDD;
    p.adc_config.reference_uv = 3300000; p.adc_config.timeout_ticks = 10;
    return p;
}

static void reset_mock(void)
{
    const mcu_hal_time_source_t time = { now, 1000 };
    ticks = 0; writes = reads = starts = stops = duties = conversions = 0;
    level = running = false; duty = call_ticks = 0; adc_raw = 2048;
    write_status = read_status = stop_status = pwm_status = adc_status = MCU_HAL_OK;
    configure_status = open_status = MCU_HAL_OK;
    mcu_hal_time_unbind(); assert(mcu_hal_time_bind(&time) == MCU_HAL_OK);
}

static void setup(pe_t *pe)
{
    pe_profile_t p = profile(); reset_mock(); assert(pe_init(pe, &p, 123) == MCU_HAL_OK);
}

static void snapshot(const pe_t *pe, uint8_t reply[PE_FRAME_SIZE])
{
    pe_spi_snapshot_reply(pe, reply);
    assert(reply[0] == 'P' && reply[1] == 'R' && reply[2] == PE_VERSION);
    assert(pe_read_u32(reply + 44) == pe_crc32(reply, 44));
}

static void send(pe_t *pe, uint8_t op, uint32_t seq, uint32_t arg)
{
    uint8_t req[PE_FRAME_SIZE];
    pe_make_request(req, op, op == PE_HELLO ? 0 : 123, seq, arg);
    pe_spi_submit_frame(pe, req, sizeof(req));
}

static void expect(pe_t *pe, pe_status_t status, pe_phase_t phase)
{
    uint8_t reply[PE_FRAME_SIZE]; snapshot(pe, reply);
    assert(reply[4] == status && reply[5] == phase);
}

static void command(pe_t *pe, uint8_t op, uint32_t seq, uint32_t arg)
{
    send(pe, op, seq, arg); expect(pe, PE_OK, PE_ACCEPTED);
    pe_service(pe); expect(pe, PE_OK, PE_APPLIED);
}

static void test_wire_and_discovery(void)
{
    pe_t pe; uint8_t req[PE_FRAME_SIZE], reply[PE_FRAME_SIZE];
    static const uint8_t golden[PE_FRAME_SIZE] = {
        0x50,0x45,0x01,0x05,0,0,0,0,0x78,0x56,0x34,0x12,
        0x04,0x03,0x02,0x01,0x01,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0,0,0,0,0,0,0,0,0,0,0,0,0xc0,0x76,0xb1,0x30
    };
    assert(pe_crc32((const uint8_t *)"123456789", 9) == UINT32_C(0xcbf43926));
    pe_make_request(req, PE_GPIO_WRITE, UINT32_C(0x12345678), UINT32_C(0x01020304), 1);
    assert(memcmp(req, golden, sizeof(req)) == 0);
    setup(&pe); assert(!configured_gpio.initial_level && !level && !running);
    assert(pe.safe_confirmed && !pe.armed && !pe.faulted);
    snapshot(&pe, reply);
    assert(pe_read_u32(reply + 24) == 7 && pe_read_u32(reply + 28) == 100);
    send(&pe, PE_HELLO, 0, 0); snapshot(&pe, reply);
    assert(reply[4] == PE_OK && pe_read_u32(reply + 8) == 123);
    assert(pe_read_u32(reply + 24) == 7 && pe_read_u32(reply + 28) == 100);
    assert(pe_read_u32(reply + 32) == 1000 && pe_read_u32(reply + 36) == 4095);
    assert(pe.accepted_sequence == 0);
    ++groups;
}

static void test_accept_apply_and_replay(void)
{
    pe_t pe; uint8_t reply[PE_FRAME_SIZE]; unsigned n;
    setup(&pe); send(&pe, PE_ARM, 1, 0);
    expect(&pe, PE_OK, PE_ACCEPTED); assert(!pe.armed && pe.applied_sequence == 0);
    pe_service(&pe); assert(pe.armed && pe.applied_sequence == 1);
    n = writes; send(&pe, PE_GPIO_WRITE, 2, 1);
    assert(writes == n && !level); expect(&pe, PE_OK, PE_ACCEPTED);
    send(&pe, PE_GPIO_WRITE, 2, 1); expect(&pe, PE_OK, PE_ACCEPTED);
    send(&pe, PE_PWM_START, 3, 0); expect(&pe, PE_BUSY, PE_FAILED);
    assert(pe.accepted_sequence == 2 && !running);
    pe_service(&pe); assert(writes == n + 1 && level);
    snapshot(&pe, reply); assert(pe_read_u32(reply + 16) == 2 && pe_read_u32(reply + 20) == 2);
    send(&pe, PE_GPIO_WRITE, 2, 1); expect(&pe, PE_OK, PE_APPLIED);
    pe_service(&pe); assert(writes == n + 1);
    send(&pe, PE_GPIO_WRITE, 2, 0); expect(&pe, PE_BAD_SEQUENCE, PE_FAILED);
    send(&pe, PE_ARM, 1, 0); expect(&pe, PE_BAD_SEQUENCE, PE_FAILED);
    send(&pe, PE_PWM_START, 4, 0); expect(&pe, PE_BAD_SEQUENCE, PE_FAILED);
    send(&pe, PE_STATUS, 0, 0); expect(&pe, PE_OK, PE_APPLIED);
    assert(pe.accepted_sequence == 2 && level); ++groups;
}

static void test_gpio_pwm_adc(void)
{
    pe_t pe; uint8_t reply[PE_FRAME_SIZE];
    setup(&pe);
    send(&pe, PE_GPIO_WRITE, 1, 1); expect(&pe, PE_NOT_ARMED, PE_FAILED);
    command(&pe, PE_GPIO_READ, 1, 0);
    command(&pe, PE_ADC_READ, 2, 0); snapshot(&pe, reply);
    assert(pe_read_u32(reply + 24) == 2048 && pe_read_u32(reply + 28) == 4095);
    assert(pe_read_u32(reply + 32) == 3300000 && pe_read_u32(reply + 36) == 1650403);
    command(&pe, PE_ARM, 3, 0);
    command(&pe, PE_GPIO_WRITE, 4, 1); assert(level);
    command(&pe, PE_GPIO_READ, 5, 0); snapshot(&pe, reply);
    assert(pe_read_u32(reply + 24) == 1);
    command(&pe, PE_PWM_DUTY, 6, 750000); snapshot(&pe, reply);
    assert(duty == 750000 && pe_read_u32(reply + 24) == 999);
    assert(pe_read_u32(reply + 28) == 750000 && pe_read_u32(reply + 36) == 750);
    command(&pe, PE_PWM_START, 7, 0); assert(running);
    command(&pe, PE_PWM_STOP, 8, 0); assert(!running);
    command(&pe, PE_DISARM, 9, 0); assert(!level && !pe.armed && pe.safe_confirmed);
    assert(reads == 2 && conversions == 1 && starts == 1 && duties == 1); ++groups;
}

static void test_malformed_and_stale(void)
{
    pe_t pe; uint8_t req[PE_FRAME_SIZE + 1]; size_t i;
    setup(&pe); command(&pe, PE_ARM, 1, 0);
    for (i = 0; i < PE_FRAME_SIZE; ++i) {
        pe_make_request(req, PE_GPIO_WRITE, 123, 2, 1); req[i] ^= 1;
        pe_spi_submit_frame(&pe, req, PE_FRAME_SIZE); expect(&pe, PE_BAD_FRAME, PE_FAILED);
        assert(pe.accepted_sequence == 1 && !level);
    }
    pe_make_request(req, PE_GPIO_WRITE, 123, 2, 1);
    for (i = 0; i <= PE_FRAME_SIZE + 1; ++i) {
        if (i == PE_FRAME_SIZE) continue;
        pe_spi_submit_frame(&pe, req, i); expect(&pe, PE_BAD_FRAME, PE_FAILED);
    }
    pe_spi_submit_frame(&pe, NULL, PE_FRAME_SIZE); expect(&pe, PE_BAD_FRAME, PE_FAILED);
    for (i = 4; i < 44; ++i) {
        if (i >= 8 && i < 20) continue;
        pe_make_request(req, PE_GPIO_WRITE, 123, 2, 1); req[i] = 1;
        pe_write_u32(req + 44, pe_crc32(req, 44));
        pe_spi_submit_frame(&pe, req, PE_FRAME_SIZE); expect(&pe, PE_BAD_FRAME, PE_FAILED);
    }
    pe_make_request(req, PE_GPIO_WRITE, 122, 2, 1);
    pe_spi_submit_frame(&pe, req, PE_FRAME_SIZE); expect(&pe, PE_BAD_SESSION, PE_FAILED);
    send(&pe, PE_GPIO_WRITE, 0, 1); expect(&pe, PE_BAD_SEQUENCE, PE_FAILED);
    send(&pe, PE_GPIO_WRITE, 2, 2); expect(&pe, PE_RANGE, PE_FAILED);
    send(&pe, PE_PWM_DUTY, 2, 1000001); expect(&pe, PE_RANGE, PE_FAILED);
    send(&pe, PE_GPIO_READ, 2, 1); expect(&pe, PE_RANGE, PE_FAILED);
    send(&pe, 255, 2, 0); expect(&pe, PE_UNSUPPORTED, PE_FAILED);
    send(&pe, PE_STATUS, 2, 0); expect(&pe, PE_BAD_FRAME, PE_FAILED);
    send(&pe, PE_HELLO, 0, 1); expect(&pe, PE_BAD_FRAME, PE_FAILED);
    assert(pe.accepted_sequence == 1 && !level); ++groups;
}

static void test_lease_and_rearm(void)
{
    pe_t pe; unsigned n;
    setup(&pe); command(&pe, PE_ARM, 1, 0); command(&pe, PE_GPIO_WRITE, 2, 1);
    ticks = 99; send(&pe, PE_GPIO_WRITE, 2, 1); assert(pe.activity == 0);
    send(&pe, PE_HELLO, 0, 0); send(&pe, PE_STATUS, 0, 0); assert(pe.activity == 0);
    pe_service(&pe); assert(pe.armed && level);
    ticks = 100; pe_service(&pe); expect(&pe, PE_OK, PE_APPLIED);
    assert(pe.health == PE_EXPIRED);
    assert(!pe.armed && !level && pe.safe_confirmed && !pe.faulted);
    n = writes; send(&pe, PE_GPIO_WRITE, 2, 1); expect(&pe, PE_OK, PE_APPLIED);
    pe_service(&pe); assert(writes == n && !level);
    command(&pe, PE_ARM, 3, 0); assert(pe.armed && !level);
    ticks = 199; command(&pe, PE_KEEPALIVE, 4, 0); assert(pe.activity == 199);
    ticks = 298; pe_service(&pe); assert(pe.armed);
    ticks = 299; pe_service(&pe); assert(!pe.armed); ++groups;
}

static void test_pending_expiry_and_wrap(void)
{
    pe_t pe; unsigned n;
    setup(&pe); ticks = UINT32_MAX - 50; command(&pe, PE_ARM, 1, 0);
    ticks = 48; send(&pe, PE_GPIO_WRITE, 2, 1); expect(&pe, PE_OK, PE_ACCEPTED);
    n = writes; ticks = 49; pe_service(&pe); expect(&pe, PE_EXPIRED, PE_FAILED);
    assert(!level && !pe.pending && pe.applied_sequence == 1 && writes == n + 1);
    send(&pe, PE_GPIO_WRITE, 2, 1); expect(&pe, PE_EXPIRED, PE_FAILED);
    command(&pe, PE_ARM, 3, 0);
    ticks = 148; send(&pe, PE_KEEPALIVE, 4, 0); ticks = 149; pe_service(&pe);
    expect(&pe, PE_EXPIRED, PE_FAILED); assert(!pe.armed); ++groups;
}

static void test_fault_and_safe_failure(void)
{
    pe_t pe; unsigned n; uint8_t reply[PE_FRAME_SIZE];
    setup(&pe); command(&pe, PE_ARM, 1, 0); command(&pe, PE_PWM_START, 2, 0);
    write_status = MCU_HAL_EIO; n = stops;
    send(&pe, PE_GPIO_WRITE, 3, 1); pe_service(&pe); expect(&pe, PE_HAL_ERROR, PE_FAILED);
    assert(pe.faulted && !pe.armed && !pe.safe_confirmed && !running && stops == n + 1);
    snapshot(&pe, reply); assert(pe_read_u32(reply + 40) == (uint32_t)(int32_t)MCU_HAL_EIO);
    send(&pe, PE_ARM, 4, 0); expect(&pe, PE_FAULTED, PE_FAILED);
    write_status = MCU_HAL_OK;
    command(&pe, PE_DISARM, 4, 0); assert(pe.safe_confirmed && pe.faulted);
    send(&pe, PE_ARM, 5, 0); expect(&pe, PE_FAULTED, PE_FAILED);
    setup(&pe); command(&pe, PE_ARM, 1, 0); stop_status = MCU_HAL_ETIMEOUT;
    ticks = 100; pe_service(&pe); expect(&pe, PE_OK, PE_APPLIED);
    assert(pe.health == PE_EXPIRED);
    assert(pe.faulted && !pe.safe_confirmed && !pe.armed); ++groups;
}

static void test_native_failure_not_applied(void)
{
    pe_t pe; unsigned n;
    setup(&pe); command(&pe, PE_ARM, 1, 0);
    adc_status = MCU_HAL_ENOTSUP; send(&pe, PE_ADC_READ, 2, 0); pe_service(&pe);
    expect(&pe, PE_HAL_ERROR, PE_FAILED); assert(pe.applied_sequence == 1 && pe.faulted);
    n = conversions; send(&pe, PE_ADC_READ, 2, 0); pe_service(&pe);
    assert(conversions == n);
    setup(&pe); adc_raw = 4096; send(&pe, PE_ADC_READ, 1, 0); pe_service(&pe);
    expect(&pe, PE_HAL_ERROR, PE_FAILED); assert(pe.applied_sequence == 0);
    setup(&pe); command(&pe, PE_ARM, 1, 0); ticks = 99; call_ticks = 2;
    send(&pe, PE_GPIO_WRITE, 2, 1); pe_service(&pe); expect(&pe, PE_EXPIRED, PE_FAILED);
    assert(!level && !pe.armed && pe.applied_sequence == 1); ++groups;
}

static void test_profiles_and_clock(void)
{
    pe_t pe; pe_profile_t p = profile();
    reset_mock(); assert(pe_init(NULL, &p, 1) == MCU_HAL_EINVAL);
    assert(pe_init(&pe, NULL, 1) == MCU_HAL_EINVAL);
    assert(pe_init(&pe, &p, 0) == MCU_HAL_EINVAL);
    p.lease_ticks = 0; assert(pe_init(&pe, &p, 1) == MCU_HAL_EINVAL);
    p = profile(); p.capabilities = 8; assert(pe_init(&pe, &p, 1) == MCU_HAL_EINVAL);
    p = profile(); p.gpio_config.analog = true; assert(pe_init(&pe, &p, 1) == MCU_HAL_EINVAL);
    p = profile(); p.gpio_config.drive = (mcu_hal_gpio_drive_t)99;
    assert(pe_init(&pe, &p, 1) == MCU_HAL_EINVAL);
    p = profile(); p.pwm_config.timeout_ticks = 100; assert(pe_init(&pe, &p, 1) == MCU_HAL_EINVAL);
    p = profile(); p.adc_full_scale = 0; assert(pe_init(&pe, &p, 1) == MCU_HAL_EINVAL);
    p = profile(); mcu_hal_time_unbind(); assert(pe_init(&pe, &p, 1) == MCU_HAL_ESTATE);
    send(&pe, PE_HELLO, 0, 0); expect(&pe, PE_NOT_INITIALIZED, PE_FAILED);
    setup(&pe); command(&pe, PE_ARM, 1, 0); mcu_hal_time_unbind(); pe_service(&pe);
    expect(&pe, PE_OK, PE_APPLIED); assert(pe.health == PE_HAL_ERROR && pe.faulted && !pe.armed);
    reset_mock(); p = profile(); p.capabilities = PE_CAP_GPIO;
    p.gpio_config.direction = MCU_HAL_GPIO_INPUT;
    assert(pe_init(&pe, &p, 123) == MCU_HAL_OK);
    send(&pe, PE_PWM_START, 1, 0); expect(&pe, PE_UNSUPPORTED, PE_FAILED);
    send(&pe, PE_GPIO_WRITE, 1, 1); expect(&pe, PE_UNSUPPORTED, PE_FAILED);
    command(&pe, PE_GPIO_READ, 1, 0);
    reset_mock(); p = profile(); configure_status = MCU_HAL_EIO;
    assert(pe_init(&pe, &p, 123) == MCU_HAL_EIO);
    assert(pe.faulted && !pe.safe_confirmed);
    reset_mock(); open_status = MCU_HAL_ENOTSUP;
    assert(pe_init(&pe, &p, 123) == MCU_HAL_ENOTSUP);
    assert(pe.faulted && !pe.safe_confirmed); ++groups;
}

static void test_sequence_exhaustion_and_fresh_boot(void)
{
    pe_t pe; pe_profile_t p = profile(); uint8_t req[PE_FRAME_SIZE];
    setup(&pe); pe.accepted_sequence = UINT32_MAX - 1;
    command(&pe, PE_ARM, UINT32_MAX, 0);
    send(&pe, PE_KEEPALIVE, 0, 0); expect(&pe, PE_BAD_SEQUENCE, PE_FAILED);
    send(&pe, PE_KEEPALIVE, 1, 0); expect(&pe, PE_BAD_SEQUENCE, PE_FAILED);
    ticks = 100; pe_service(&pe); assert(!pe.armed);
    reset_mock(); assert(pe_init(&pe, &p, 124) == MCU_HAL_OK);
    pe_make_request(req, PE_ARM, 123, 1, 0); pe_spi_submit_frame(&pe, req, sizeof(req));
    expect(&pe, PE_BAD_SESSION, PE_FAILED); assert(!pe.armed && !pe.pending); ++groups;
}

static void test_spi_pipeline_and_noise(void)
{
    pe_t pe; uint8_t tx[PE_FRAME_SIZE], req[PE_FRAME_SIZE]; unsigned i, j;
    uint32_t random = 0x9812431u;
    setup(&pe);
    /* SPI clocks the snapshot first. Only after CS can the received command be accepted. */
    snapshot(&pe, tx); assert(tx[5] == PE_IDLE);
    send(&pe, PE_ARM, 1, 0); assert(tx[5] == PE_IDLE && !pe.armed);
    snapshot(&pe, tx); assert(tx[5] == PE_ACCEPTED);
    pe_service(&pe); snapshot(&pe, tx); assert(tx[5] == PE_APPLIED && pe.armed);
    for (i = 0; i < 10000; ++i) {
        for (j = 0; j < PE_FRAME_SIZE; ++j) {
            random = random * UINT32_C(1664525) + UINT32_C(1013904223);
            req[j] = (uint8_t)(random >> 24);
        }
        if ((i % 2) == 0) { req[0] = 'P'; req[1] = 'E'; req[2] = PE_VERSION; }
        if ((i % 3) == 0) pe_write_u32(req + 44, pe_crc32(req, 44));
        pe_spi_submit_frame(&pe, req, i % (PE_FRAME_SIZE + 2));
        pe_service(&pe); snapshot(&pe, tx);
        assert(pe.accepted_sequence == 1 && !level && !running);
    }
    ++groups;
}

static void test_evaluation_host_session(void)
{
    pe_t pe; pe_profile_t p = profile(); uint8_t req[PE_FRAME_SIZE], reply[PE_FRAME_SIZE];
    unsigned n;
    reset_mock(); assert(pe_init_host_session(&pe, &p) == MCU_HAL_OK);
    snapshot(&pe, reply);
    assert(pe.session == 0 && !pe.armed && pe.safe_confirmed);
    assert((reply[6] & PE_FLAG_NEEDS_SESSION) != 0);
    send(&pe, PE_ARM, 1, 0); expect(&pe, PE_BAD_SESSION, PE_FAILED);
    assert(!pe.pending && !pe.armed && pe.accepted_sequence == 0);
    pe_make_request(req, PE_SESSION, 0, 0, 0);
    pe_spi_submit_frame(&pe, req, sizeof(req)); expect(&pe, PE_BAD_FRAME, PE_FAILED);
    pe_make_request(req, PE_SESSION, 123, 1, 0);
    pe_spi_submit_frame(&pe, req, sizeof(req)); expect(&pe, PE_BAD_FRAME, PE_FAILED);
    pe_make_request(req, PE_SESSION, 123, 0, 0); n = writes;
    pe_spi_submit_frame(&pe, req, sizeof(req)); expect(&pe, PE_OK, PE_APPLIED);
    assert(pe.session == 123 && !pe.armed && pe.accepted_sequence == 0 && writes == n);
    snapshot(&pe, reply); assert(!(reply[6] & PE_FLAG_NEEDS_SESSION));
    pe_spi_submit_frame(&pe, req, sizeof(req)); expect(&pe, PE_OK, PE_APPLIED);
    pe_write_u32(req + 8, 124); pe_write_u32(req + 44, pe_crc32(req, 44));
    pe_spi_submit_frame(&pe, req, sizeof(req)); expect(&pe, PE_BAD_SESSION, PE_FAILED);
    command(&pe, PE_ARM, 1, 0);
    pe_make_request(req, PE_SESSION, 123, 0, 0);
    pe_spi_submit_frame(&pe, req, sizeof(req)); expect(&pe, PE_BAD_SESSION, PE_FAILED);
    assert(pe.armed && pe.accepted_sequence == 1);
    reset_mock(); assert(pe_init_host_session(&pe, &p) == MCU_HAL_OK);
    send(&pe, PE_ARM, 1, 0); expect(&pe, PE_BAD_SESSION, PE_FAILED);
    pe_service(&pe); assert(!pe.armed && !level && !running);
    setup(&pe); pe_make_request(req, PE_SESSION, 123, 0, 0);
    pe_spi_submit_frame(&pe, req, sizeof(req)); expect(&pe, PE_UNSUPPORTED, PE_FAILED);
    reset_mock(); configure_status = MCU_HAL_EIO;
    assert(pe_init_host_session(&pe, &p) == MCU_HAL_EIO);
    assert(!pe.host_session && pe.faulted);
    ++groups;
}

int main(void)
{
    test_wire_and_discovery(); test_accept_apply_and_replay(); test_gpio_pwm_adc();
    test_malformed_and_stale(); test_lease_and_rearm(); test_pending_expiry_and_wrap();
    test_fault_and_safe_failure(); test_native_failure_not_applied(); test_profiles_and_clock();
    test_sequence_exhaustion_and_fresh_boot(); test_spi_pipeline_and_noise();
    test_evaluation_host_session();
    printf("port extender: %u test groups PASS (including 10000 malformed/noise frames)\n", groups);
    return 0;
}

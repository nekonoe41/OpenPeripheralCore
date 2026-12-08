#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "touch/mtch2120.h"
#if defined(TEST_MTCH2120_BRIDGE)
#include "touch/pe_mtch2120.h"
#endif

typedef struct {
    uint8_t memory[0x211a];
    unsigned starts, polls, cancels, writes, pending_polls;
    unsigned fail_count;
    uint16_t fail_register, mismatch_register;
    mtch2120_bus_status_t failure;
    bool pending, never_complete, fail_write, mismatch;
    const uint8_t *tx;
    uint8_t tx_copy[4], *rx;
    size_t tx_length, rx_length;
    uint8_t expected_address;
} bus_t;

static uint16_t reg_of(const uint8_t *tx)
{
    return (uint16_t)(((uint16_t)tx[0] << 8) | tx[1]);
}

static void set16(bus_t *b, uint16_t reg, uint16_t value)
{
    b->memory[reg] = (uint8_t)value;
    b->memory[reg + 1] = (uint8_t)(value >> 8);
}

static mtch2120_bus_status_t complete(bus_t *b)
{
    uint16_t reg = reg_of(b->tx);
    assert(memcmp(b->tx, b->tx_copy, b->tx_length) == 0);
    if (b->fail_count && reg == b->fail_register &&
        (b->rx_length == 0) == b->fail_write) {
        --b->fail_count;
        if (b->rx_length) memset(b->rx, 0xee, b->rx_length);
        return b->failure;
    }
    if (b->rx_length) {
        assert(b->tx_length == 2);
        assert((size_t)reg + b->rx_length <= sizeof(b->memory));
        memcpy(b->rx, b->memory + reg, b->rx_length);
        if (b->mismatch && reg == b->mismatch_register) b->rx[0] ^= 1u;
    } else {
        assert(b->tx_length == 3 || b->tx_length == 4);
        ++b->writes;
        /* No save, reset, topology, GPIO or low-power writes are allowed. */
        assert(reg == 0x1f00 || reg == 0x1600 || reg == 0x1607 ||
               (reg >= 0x1200 && reg < 0x120c));
        if (reg == 0x1f00) {
            assert((b->tx[2] & 3u) == 0);
            assert((b->tx[3] & 0x38u) == 0);
        }
        memcpy(b->memory + reg, b->tx + 2, b->tx_length - 2);
    }
    return MTCH2120_BUS_OK;
}

static mtch2120_bus_status_t start(void *context, uint8_t address,
    const uint8_t *tx, size_t tx_length, uint8_t *rx, size_t rx_length)
{
    bus_t *b = context;
    assert(!b->pending);
    assert(address == b->expected_address);
    assert(tx_length >= 2 && tx_length <= sizeof(b->tx_copy));
    assert(rx_length <= 24);
    ++b->starts;
    b->tx = tx; b->rx = rx;
    b->tx_length = tx_length; b->rx_length = rx_length;
    memcpy(b->tx_copy, tx, tx_length);
    if (b->pending_polls || b->never_complete) {
        b->pending = true;
        return MTCH2120_BUS_PENDING;
    }
    return complete(b);
}

static mtch2120_bus_status_t poll(void *context)
{
    bus_t *b = context;
    assert(b->pending);
    ++b->polls;
    if (b->never_complete) return MTCH2120_BUS_PENDING;
    if (b->pending_polls) --b->pending_polls;
    if (b->pending_polls) return MTCH2120_BUS_PENDING;
    b->pending = false;
    return complete(b);
}

static void cancel(void *context)
{
    bus_t *b = context;
    assert(b->pending);
    ++b->cancels;
    b->pending = false;
}

static mtch2120_profile_t profile(void)
{
    mtch2120_profile_t p = {0x20, 0x000f, 100, 200, 2};
    return p;
}

static void initialize(mtch2120_t *d, bus_t *b)
{
    unsigned i;
    mtch2120_transport_t transport = {b, start, poll, cancel};
    mtch2120_profile_t p = profile();
    memset(b, 0, sizeof(*b));
    b->expected_address = p.address;
    b->memory[0] = MTCH2120_DEVICE_ID;
    b->memory[1] = MTCH2120_REVIEWED_VERSION;
    b->memory[2] = 1; b->memory[3] = 0x1f; b->memory[4] = 0x11;
    set16(b, 5, 0x1040);
    set16(b, 0x0100, 1);
    set16(b, 0x1f00, 0x07d0);
    for (i = 0; i < MTCH2120_CHANNELS; ++i) {
        b->memory[0x0e00 + i] = 1;
        b->memory[0x0400 + i] = 3;
        set16(b, (uint16_t)(0x0200 + 2*i), (uint16_t)(500 + i));
        set16(b, (uint16_t)(0x0300 + 2*i), (uint16_t)(480 + i));
    }
    assert(mtch2120_init(d, &transport, &p) == MTCH2120_OK);
}

static mtch2120_status_t step(mtch2120_t *d, bus_t *b, uint32_t now)
{
    unsigned actions = b->starts + b->polls + b->cancels;
    mtch2120_status_t s = mtch2120_service(d, now);
    assert(b->starts + b->polls + b->cancels <= actions + 1);
    return s;
}

static mtch2120_status_t drain(mtch2120_t *d, bus_t *b, uint32_t now)
{
    unsigned n;
    mtch2120_status_t s = MTCH2120_PENDING;
    for (n = 0; n < 100 && s == MTCH2120_PENDING; ++n)
        s = step(d, b, now + n);
    assert(s != MTCH2120_PENDING);
    return s;
}

static void ready(mtch2120_t *d, bus_t *b)
{
    initialize(d, b);
    assert(mtch2120_probe(d, 0) == MTCH2120_PENDING);
    assert(drain(d, b, 0) == MTCH2120_OK);
}

static mtch2120_config_t config(void)
{
    mtch2120_config_t c;
    unsigned i;
    memset(&c, 0, sizeof(c));
    c.measurement_period_ms = 30; c.detect_integration = 3;
    for (i = 0; i < MTCH2120_CHANNELS; ++i) c.threshold[i] = (uint8_t)(20 + i);
    return c;
}

static void test_probe_and_arguments(void)
{
    mtch2120_t d;
    bus_t b;
    mtch2120_identity_t id;
    mtch2120_transport_t transport = {&b, start, poll, cancel};
    mtch2120_profile_t p = profile();
    initialize(&d, &b);
    assert(mtch2120_capabilities(&d) == 0);
    assert(mtch2120_request_snapshot(&d, 0, false) == MTCH2120_NOT_READY);
    assert(mtch2120_init(NULL, &transport, &p) == MTCH2120_BAD_ARGUMENT);
    p.address = 0x40;
    assert(mtch2120_init(&d, &transport, &p) == MTCH2120_BAD_ARGUMENT);
    p = profile(); p.button_mask = 0x1000;
    assert(mtch2120_init(&d, &transport, &p) == MTCH2120_BAD_ARGUMENT);
    p = profile(); p.operation_timeout_ms = 0x80000000u;
    assert(mtch2120_init(&d, &transport, &p) == MTCH2120_BAD_ARGUMENT);
    p = profile(); p.read_retries = 4;
    assert(mtch2120_init(&d, &transport, &p) == MTCH2120_BAD_ARGUMENT);
    p = profile(); p.address = 0x21; b.expected_address = 0x21;
    assert(mtch2120_init(&d, &transport, &p) == MTCH2120_OK);
    assert(mtch2120_probe(&d, 0) == MTCH2120_PENDING);
    assert(mtch2120_probe(&d, 0) == MTCH2120_BUSY);
    assert(drain(&d, &b, 0) == MTCH2120_OK);
    assert(b.starts == 5 && b.writes == 0);
    assert(mtch2120_get_identity(&d, &id) == MTCH2120_OK);
    assert(id.device_id == 0x0b && id.version == 0x10);
    assert(id.features == 0x111f01 && id.saved_crc == 0x1040);
    assert(id.enabled_mask == 0x0fff && !id.crc_input_erratum_possible);
    assert(mtch2120_capabilities(&d) ==
           (MTCH2120_CAP_BUTTONS | MTCH2120_CAP_RAW_DIAGNOSTICS));
}

static void test_rejected_device_configs(void)
{
    mtch2120_t d;
    bus_t b;
    unsigned i;
    const uint16_t registers[] = {0, 1, 2, 0x0101, 0x1f00, 0x0e00,
                                  0x0e0c, 0x2100, 0x0e00};
    const uint8_t values[] = {0, 0x11, 0, 4, 0xd2, 0, 1, 1, 5};
    const mtch2120_status_t expected[] = {MTCH2120_WRONG_DEVICE,
        MTCH2120_UNREVIEWED_VERSION, MTCH2120_UNSUPPORTED_CONFIG,
        MTCH2120_DEVICE_FAULT, MTCH2120_UNSUPPORTED_CONFIG,
        MTCH2120_UNSUPPORTED_CONFIG, MTCH2120_UNSUPPORTED_CONFIG,
        MTCH2120_UNSUPPORTED_CONFIG, MTCH2120_UNSUPPORTED_CONFIG};
    for (i = 0; i < sizeof(values); ++i) {
        initialize(&d, &b);
        b.memory[registers[i]] = values[i];
        assert(mtch2120_probe(&d, 0) == MTCH2120_PENDING);
        assert(drain(&d, &b, 0) == expected[i]);
        assert(mtch2120_capabilities(&d) == 0);
        assert(b.writes == 0);
    }
    initialize(&d, &b);
    d.profile.button_mask = 0x0800;
    b.memory[0x1f00] |= 8;
    assert(mtch2120_probe(&d, 0) == MTCH2120_PENDING);
    assert(drain(&d, &b, 0) == MTCH2120_UNSUPPORTED_CONFIG);
    initialize(&d, &b);
    set16(&b, 0x2100, 0x1000); /* dedicated GPIO: not an electrode conflict */
    assert(mtch2120_probe(&d, 0) == MTCH2120_PENDING);
    assert(drain(&d, &b, 0) == MTCH2120_OK);
    assert(d.identity.crc_input_erratum_possible);
}

static void test_samples_and_staleness(void)
{
    mtch2120_t d;
    bus_t b;
    mtch2120_snapshot_t s;
    ready(&d, &b);
    b.memory[0x0401] = b.memory[0x0403] = 0x85;
    set16(&b, 0x0102, 0xf00a); /* lumps and unselected inputs are never buttons */
    assert(mtch2120_request_snapshot(&d, 20, true) == MTCH2120_PENDING);
    assert(mtch2120_get_snapshot(&d, 20, &s) == MTCH2120_NO_SAMPLE && !s.valid);
    b.pending_polls = 2;
    assert(step(&d, &b, 20) == MTCH2120_PENDING);
    assert(step(&d, &b, 21) == MTCH2120_PENDING);
    assert(drain(&d, &b, 22) == MTCH2120_OK);
    assert(mtch2120_get_snapshot(&d, 30, &s) == MTCH2120_OK);
    assert(s.valid && s.buttons == 10 && s.button_mask == 15 && s.sequence == 1);
    assert(s.raw_valid && !s.raw_atomic);
    assert(s.signal[3] == 503 && s.reference[3] == 483 && s.signal[4] == 0);
    assert(mtch2120_get_snapshot(&d, 219, &s) == MTCH2120_OK);
    assert(mtch2120_get_snapshot(&d, 220, &s) == MTCH2120_STALE && !s.valid);
    assert(mtch2120_request_snapshot(&d, 230, false) == MTCH2120_PENDING);
    assert(drain(&d, &b, 230) == MTCH2120_OK);
    assert(mtch2120_get_snapshot(&d, 240, &s) == MTCH2120_OK);
    assert(s.sequence == 2 && !s.raw_valid && s.signal[0] == 0);
    /* A state/button transition is inconclusive, not a published old sample. */
    b.memory[0x0401] = 3;
    assert(mtch2120_request_snapshot(&d, 250, false) == MTCH2120_PENDING);
    assert(drain(&d, &b, 250) == MTCH2120_INCONSISTENT);
    assert(mtch2120_get_snapshot(&d, 260, &s) == MTCH2120_NO_SAMPLE);
    assert(!s.valid && s.buttons == 0 && s.signal[0] == 0);
}

static void test_calibration_and_faults(void)
{
    mtch2120_t d;
    bus_t b;
    unsigned i;
    const uint8_t states[] = {0, 1, 2, 7, 8, 9, 0xff};
    for (i = 0; i < sizeof(states); ++i) {
        ready(&d, &b);
        b.memory[0x0400] = states[i];
        assert(mtch2120_request_snapshot(&d, 10, false) == MTCH2120_PENDING);
        assert(drain(&d, &b, 10) ==
               (states[i] == 1 || states[i] == 2 || states[i] == 7 ?
                MTCH2120_CALIBRATING : MTCH2120_DEVICE_FAULT));
        assert(!d.sample.valid);
    }
    ready(&d, &b);
    b.memory[0x0101] = 1;
    assert(mtch2120_request_snapshot(&d, 10, false) == MTCH2120_PENDING);
    assert(drain(&d, &b, 10) == MTCH2120_DEVICE_FAULT);
    assert(!d.ready && !d.sample.valid);
}

static void test_deadlines_retries_cancel(void)
{
    mtch2120_t d;
    bus_t b;
    unsigned before;
    initialize(&d, &b);
    b.fail_register = 0; b.fail_count = 2; b.failure = MTCH2120_BUS_NACK;
    assert(mtch2120_probe(&d, 0) == MTCH2120_PENDING);
    assert(drain(&d, &b, 0) == MTCH2120_OK && b.starts == 7);
    initialize(&d, &b);
    b.fail_count = 3; b.failure = MTCH2120_BUS_ARBITRATION;
    assert(mtch2120_probe(&d, 0) == MTCH2120_PENDING);
    assert(drain(&d, &b, 0) == MTCH2120_ARBITRATION && b.starts == 3);
    initialize(&d, &b);
    b.never_complete = true;
    assert(mtch2120_probe(&d, UINT32_MAX - 49u) == MTCH2120_PENDING);
    assert(step(&d, &b, UINT32_MAX - 49u) == MTCH2120_PENDING);
    assert(step(&d, &b, 49) == MTCH2120_PENDING);
    assert(step(&d, &b, 50) == MTCH2120_TIMEOUT);
    assert(b.cancels == 1 && !b.pending);
    before = b.starts;
    assert(step(&d, &b, 51) == MTCH2120_TIMEOUT && b.starts == before);
    initialize(&d, &b);
    assert(mtch2120_probe(&d, 0) == MTCH2120_PENDING);
    assert(step(&d, &b, 100) == MTCH2120_TIMEOUT && b.starts == 0);
    initialize(&d, &b);
    b.never_complete = true;
    assert(mtch2120_probe(&d, 0) == MTCH2120_PENDING);
    assert(step(&d, &b, 0) == MTCH2120_PENDING);
    mtch2120_cancel(&d);
    assert(b.cancels == 1 && d.status == MTCH2120_CANCELLED);
    mtch2120_cancel(&d);
    assert(b.cancels == 1);
    b.never_complete = false;
    assert(mtch2120_probe(&d, 10) == MTCH2120_PENDING);
    assert(drain(&d, &b, 10) == MTCH2120_OK);
    /* Retries cannot restart the whole-operation deadline. */
    initialize(&d, &b);
    b.fail_count = 2; b.failure = MTCH2120_BUS_NACK;
    assert(mtch2120_probe(&d, 0) == MTCH2120_PENDING);
    assert(step(&d, &b, 99) == MTCH2120_PENDING);
    assert(step(&d, &b, 100) == MTCH2120_TIMEOUT && b.starts == 1);
}

static void test_runtime_config(void)
{
    mtch2120_t d;
    bus_t b;
    mtch2120_config_t c = config();
    unsigned i;
    ready(&d, &b);
    /* ET-on -> off needs all-button recalibration; refuse before any write. */
    assert(mtch2120_configure(&d, &c, 10) == MTCH2120_PENDING);
    assert(drain(&d, &b, 10) == MTCH2120_UNSUPPORTED_CONFIG && b.writes == 0);
    ready(&d, &b);
    b.memory[0x1f01] &= (uint8_t)~1u; /* separately provisioned/calibrated */
    assert(mtch2120_configure(&d, &c, 10) == MTCH2120_PENDING);
    assert(drain(&d, &b, 10) == MTCH2120_OK);
    assert(d.configuration_verified && b.writes == 7);
    assert(b.memory[0x1f00] == 0xd0 && b.memory[0x1f01] == 6);
    assert(b.memory[0x1600] == 30 && b.memory[0x1607] == 3);
    for (i = 0; i < 4; ++i) assert(b.memory[0x1200+i] == 20+i);
    assert(b.memory[0x1204] == 0);
    c.easy_tune = true;
    assert(mtch2120_configure(&d, &c, 40) == MTCH2120_PENDING);
    assert(drain(&d, &b, 40) == MTCH2120_OK && b.writes == 10);
    assert(b.memory[0x1f01] == 7);
    ready(&d, &b);
    b.mismatch = true; b.mismatch_register = 0x1600;
    assert(mtch2120_configure(&d, &c, 10) == MTCH2120_PENDING);
    assert(drain(&d, &b, 10) == MTCH2120_VERIFY_FAILED);
    assert(!d.ready && !d.configuration_verified);
    /* Failed writes are never retried, even an ambiguous NACK. */
    ready(&d, &b);
    b.fail_write = true; b.fail_register = 0x1f00;
    b.fail_count = 2; b.failure = MTCH2120_BUS_NACK;
    assert(mtch2120_configure(&d, &c, 10) == MTCH2120_PENDING);
    assert(drain(&d, &b, 10) == MTCH2120_NACK && b.fail_count == 1);
    assert(!d.ready && !d.configuration_verified);
    /* Device-returned transport errors remain distinct and are not retried. */
    ready(&d, &b);
    b.fail_count = 1; b.failure = MTCH2120_BUS_TIMEOUT; b.fail_register = 0x0100;
    assert(mtch2120_request_snapshot(&d, 10, false) == MTCH2120_PENDING);
    assert(drain(&d, &b, 10) == MTCH2120_TIMEOUT);
    b.fail_count = 1; b.failure = MTCH2120_BUS_IO;
    assert(mtch2120_request_snapshot(&d, 20, false) == MTCH2120_PENDING);
    assert(drain(&d, &b, 20) == MTCH2120_IO_ERROR);
}

#if defined(TEST_MTCH2120_BRIDGE)
static mcu_hal_tick_t bridge_ticks;
static mcu_hal_tick_t bridge_now(void) { return bridge_ticks; }

static mcu_hal_status_t bridge_frame(mcu_hal_touch_t *touch)
{
    unsigned i;
    mcu_hal_status_t s = MCU_HAL_EBUSY;
    for (i = 0; i < 100 && s == MCU_HAL_EBUSY; ++i) {
        bridge_ticks += 1000;
        s = mcu_hal_touch_service(touch);
    }
    assert(s != MCU_HAL_EBUSY);
    return s;
}

static void test_common_bridge(void)
{
    const mcu_hal_time_source_t clock = {bridge_now, 1};
    mtch2120_t d;
    bus_t b;
    pe_mtch2120_t a;
    mcu_hal_touch_t touch = {0};
    mcu_hal_touch_snapshot_t snapshot;
    mcu_hal_touch_caps_t caps;
    initialize(&d, &b);
    bridge_ticks = UINT32_MAX - 2500;
    mcu_hal_time_unbind();
    assert(mcu_hal_time_bind(&clock) == MCU_HAL_OK);
    assert(pe_mtch2120_bind(&touch, &a, &d, 20000) == MCU_HAL_OK);
    assert(mcu_hal_touch_capabilities(&touch, &caps) == MCU_HAL_OK);
    assert(caps.features == MCU_HAL_TOUCH_CAP_BUTTONS && caps.button_mask == 15);
    b.memory[0x0400] = 0x85; set16(&b, 0x0102, 1);
    assert(bridge_frame(&touch) == MCU_HAL_OK);
    assert(a.now_ms >= 10 && a.now_ms < 100); /* Native clock wrapped. */
    assert(mcu_hal_touch_read(&touch, &snapshot) == MCU_HAL_OK);
    assert(snapshot.frame.valid_sensors == 15 && snapshot.frame.buttons == 1);
    assert(snapshot.frame.signal[0] == 0 && caps.scroller_count == 0);
    b.memory[0x0400] = 2;
    assert(bridge_frame(&touch) == MCU_HAL_OK);
    assert(mcu_hal_touch_read(&touch, &snapshot) == MCU_HAL_OK);
    assert(snapshot.frame.valid_sensors == 0 && snapshot.frame.buttons == 0);
    assert(snapshot.frame.calibrating_sensors == 15 && !a.stopped);
    b.memory[0x0400] = 3; set16(&b, 0x0102, 0);
    assert(bridge_frame(&touch) == MCU_HAL_OK);
    assert(mcu_hal_touch_read(&touch, &snapshot) == MCU_HAL_OK);
    assert(snapshot.frame.valid_sensors == 15 && snapshot.frame.buttons == 0);
    b.memory[0x0400] = 0x85; /* Changed between sensor and bitmap observations. */
    assert(bridge_frame(&touch) == MCU_HAL_OK);
    assert(mcu_hal_touch_read(&touch, &snapshot) == MCU_HAL_OK);
    assert(snapshot.frame.valid_sensors == 0 && snapshot.frame.fault_sensors == 15);
    set16(&b, 0x0102, 1);
    assert(bridge_frame(&touch) == MCU_HAL_OK);
    bridge_ticks += 20000;
    assert(mcu_hal_touch_read(&touch, &snapshot) == MCU_HAL_ETIMEOUT);
    assert(snapshot.frame.valid_sensors == 0 && snapshot.frame.buttons == 0);
    b.fail_register = 0x0100; b.fail_count = 3; b.failure = MTCH2120_BUS_NACK;
    assert(bridge_frame(&touch) == MCU_HAL_ENACK && a.stopped);
    assert(mcu_hal_touch_service(&touch) == MCU_HAL_ENACK);
    assert(mcu_hal_touch_read(&touch, &snapshot) == MCU_HAL_ENACK);
    assert(snapshot.frame.valid_sensors == 0 && snapshot.frame.buttons == 0);
    mcu_hal_touch_unbind(&touch);
    assert(!touch.bound && !d.active);
}
#endif

int main(void)
{
    test_probe_and_arguments();
    test_rejected_device_configs();
    test_samples_and_staleness();
    test_calibration_and_faults();
    test_deadlines_retries_cancel();
    test_runtime_config();
#if defined(TEST_MTCH2120_BRIDGE)
    test_common_bridge();
#endif
    puts("MTCH2120 mocked-bus tests: PASS (no physical HIL claim)");
    return 0;
}

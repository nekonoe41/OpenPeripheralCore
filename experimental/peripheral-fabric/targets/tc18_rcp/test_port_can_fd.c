/* Independent tests of the bounded RCP port wrapper, not ISO-TP conformance.
 * Only core/port.h is taken from the unchanged upstream TC18 source tree.
 * The fake driver is asynchronous: it copies frames and completes them later.
 */
#ifdef NDEBUG
#error "Port boundary tests require assertions enabled (-UNDEBUG)."
#endif
#include "port_can_fd.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned checks, test_cases;
#define CHECK(expression) do { ++checks; assert(expression); } while (0)

typedef struct {
    vhrc_can_frame frame;
    uint64_t token;
} recorded_frame;

typedef struct {
    recorded_frame frames[128];
    unsigned count, consumed, calls;
    int acceptance; /* 1 accepts, 0 is busy, -1 rejects. */
} fake_driver;

typedef struct {
    rcp_port_t port;
    vhrc_rcp_can_packet tx[2], rx[2];
    fake_driver driver;
} fixture;

static int driver_send(void *context, const vhrc_can_frame *frame, uint64_t token)
{
    fake_driver *driver = context;
    driver->calls++;
    if (driver->acceptance <= 0) return driver->acceptance;
    CHECK(driver->count < sizeof driver->frames / sizeof driver->frames[0]);
    driver->frames[driver->count].frame = *frame;
    driver->frames[driver->count].token = token;
    driver->count++;
    return 1;
}

static vhrc_rcp_can_config configuration(fixture *f, int reverse)
{
    vhrc_rcp_can_config c;
    memset(&c, 0, sizeof c);
    c.transport.tx_id = reverse ? 0x601u : 0x600u;
    c.transport.rx_id = reverse ? 0x600u : 0x601u;
    c.transport.brs = 1;
    c.transport.max_pdu = VHRC_CAN_TRANSPORT_MAX_PDU;
    c.transport.rx_block_size = 3;
    c.transport.wait_frame_limit = 1;
    c.transport.pad_byte = 0xcc;
    c.transport.check_padding = 1;
    c.transport.send_timeout_us = 1000;
    c.transport.fc_timeout_us = 1000;
    c.transport.cf_timeout_us = 1000;
    c.local_address[0] = c.peer_address[0] = 2;
    c.local_address[5] = reverse ? 2 : 1;
    c.peer_address[5] = reverse ? 1 : 2;
    c.tx_slots = f->tx;
    c.rx_slots = f->rx;
    c.tx_capacity = c.rx_capacity = 2;
    c.driver_context = &f->driver;
    c.send_frame = driver_send;
    return c;
}

static void initialize(fixture *f, int reverse, uint64_t now)
{
    memset(f, 0, sizeof *f);
    f->driver.acceptance = 1;
    vhrc_rcp_can_config c = configuration(f, reverse);
    CHECK(vhrc_rcp_can_port_init(&f->port, &c, now) == VHRC_CAN_OK);
}

static vhrc_can_frame single_frame(const fixture *f, uint8_t byte)
{
    vhrc_can_frame frame;
    memset(&frame, 0, sizeof frame);
    frame.id = f->port.config.transport.rx_id;
    frame.flags = VHRC_CAN_FD;
    frame.len = 2;
    frame.data[0] = 1; /* Standard ISO-TP SF: one byte of PDU. */
    frame.data[1] = byte;
    return frame;
}

static void fault_blocks_dispatch(fixture *f, int error)
{
    uint8_t output[8], byte = 0x44;
    vhrc_can_frame incoming = single_frame(f, 0x55);
    unsigned driver_calls = f->driver.calls;
    uint32_t accepted = f->port.accepted_pdus;
    size_t queued_rx = f->port.rx_count;
    CHECK(f->port.fault == error && f->port.fault_count == 1);
    CHECK(rcp_port_send(&f->port, &byte, 1) == error);
    CHECK(vhrc_rcp_can_port_poll(&f->port, f->port.now_us) == error);
    CHECK(vhrc_rcp_can_port_receive(&f->port, &incoming, f->port.now_us) == error);
    CHECK(vhrc_rcp_can_port_read(&f->port, output, sizeof output) == error);
    CHECK(f->port.accepted_pdus == accepted && f->port.rx_count == queued_rx);
    CHECK(f->driver.calls == driver_calls && f->port.fault_count == 1);
}

static void deliver_one(fixture *source, fixture *destination, uint64_t now)
{
    if (source->driver.consumed == source->driver.count) return;
    recorded_frame sent = source->driver.frames[source->driver.consumed++];
    CHECK(vhrc_rcp_can_port_tx_complete(&source->port, sent.token, 1, now) == VHRC_CAN_OK);
    CHECK(vhrc_rcp_can_port_receive(&destination->port, &sent.frame, now) == VHRC_CAN_OK);
}

static void test_complete_pdus_fifo_and_short_buffer(void)
{
    fixture source, destination;
    uint8_t input[VHRC_CAN_TRANSPORT_MAX_PDU], expected[sizeof input], output[sizeof input];
    const uint8_t tail[] = {0xa1, 0xb2, 0xc3};
    initialize(&source, 0, 0);
    initialize(&destination, 1, 0);
    for (size_t i = 0; i < sizeof input; i++) input[i] = (uint8_t)(29u * i + 7u);
    memcpy(expected, input, sizeof input);
    CHECK(rcp_port_send(&source.port, input, sizeof input) == (int)sizeof input);
    CHECK(rcp_port_send_to(&source.port, source.port.config.peer_address,
                          tail, sizeof tail) == (int)sizeof tail);
    CHECK(source.port.accepted_pdus == 2 && source.port.completed_pdus == 0);
    CHECK(source.driver.calls == 0); /* send success is queue acceptance only. */
    memset(input, 0, sizeof input); /* Caller may reuse its buffer after acceptance. */
    CHECK(vhrc_rcp_can_port_poll(&source.port, 0) == VHRC_CAN_OK);
    CHECK(source.driver.count == 1 && source.port.completed_pdus == 0);
    deliver_one(&source, &destination, 0);
    CHECK(destination.port.rx_count == 0);
    CHECK(vhrc_rcp_can_port_read(&destination.port, output, sizeof output) == 0);
    uint64_t now = 1;
    for (; now < 1024 && (source.port.completed_pdus != 2 || destination.port.rx_count != 2); now++) {
        int status = vhrc_rcp_can_port_poll(&source.port, now);
        CHECK(status == VHRC_CAN_OK || status == VHRC_CAN_BUSY);
        status = vhrc_rcp_can_port_poll(&destination.port, now);
        CHECK(status == VHRC_CAN_OK || status == VHRC_CAN_BUSY);
        deliver_one(&source, &destination, now);
        deliver_one(&destination, &source, now);
    }
    CHECK(now < 1024 && source.port.completed_pdus == 2);
    CHECK(destination.port.received_pdus == 2 && destination.port.rx_count == 2);
    memset(output, 0x5a, sizeof output);
    CHECK(vhrc_rcp_can_port_read(&destination.port, output, sizeof output - 1) == VHRC_CAN_ERR_LENGTH);
    CHECK(destination.port.rx_count == 2 && destination.port.rx_head == 0);
    CHECK(destination.port.fault == 0 && output[0] == 0x5a && output[sizeof output - 1] == 0x5a);
    CHECK(vhrc_rcp_can_port_read(&destination.port, output, sizeof output) == (int)sizeof output);
    CHECK(memcmp(output, expected, sizeof output) == 0);
    CHECK(vhrc_rcp_can_port_read(&destination.port, output, sizeof output) == (int)sizeof tail);
    CHECK(memcmp(output, tail, sizeof tail) == 0);
    CHECK(vhrc_rcp_can_port_read(&destination.port, output, sizeof output) == 0);
    CHECK(destination.port.rx_count == 0 && source.port.tx_count == 0 && !source.port.tx_active);
    /* Reuse queue storage after wraparound, without exposing old bytes. */
    vhrc_can_frame frame = single_frame(&destination, 0x79);
    CHECK(vhrc_rcp_can_port_receive(&destination.port, &frame, now) == VHRC_CAN_OK);
    CHECK(vhrc_rcp_can_port_read(&destination.port, output, 0) == VHRC_CAN_ERR_LENGTH);
    CHECK(vhrc_rcp_can_port_read(&destination.port, output, sizeof output) == 1 && output[0] == 0x79);
    test_cases++;
}

static void test_tx_queue_overflow_latches(void)
{
    fixture f;
    uint8_t byte = 1;
    initialize(&f, 0, 0);
    CHECK(rcp_port_send(&f.port, &byte, 1) == 1);
    CHECK(rcp_port_send(&f.port, &byte, 1) == 1);
    CHECK(rcp_port_send(&f.port, &byte, 1) == VHRC_CAN_ERR_OVERFLOW);
    CHECK(f.port.tx_count == 2 && f.port.accepted_pdus == 2 && f.driver.calls == 0);
    fault_blocks_dispatch(&f, VHRC_CAN_ERR_OVERFLOW);
    CHECK(vhrc_rcp_can_port_reset(&f.port, 1) == VHRC_CAN_OK);
    CHECK(!f.port.fault && !f.port.tx_count && !f.port.tx_active);
    CHECK(vhrc_rcp_can_port_poll(&f.port, 1) == VHRC_CAN_OK && f.driver.calls == 0);
    test_cases++;
}

static void test_rx_overflow_blocks_already_queued_dispatch(void)
{
    fixture f;
    initialize(&f, 0, 0);
    vhrc_can_frame frame = single_frame(&f, 1);
    CHECK(vhrc_rcp_can_port_receive(&f.port, &frame, 0) == VHRC_CAN_OK);
    frame.data[1] = 2;
    CHECK(vhrc_rcp_can_port_receive(&f.port, &frame, 1) == VHRC_CAN_OK);
    frame.data[1] = 3;
    CHECK(vhrc_rcp_can_port_receive(&f.port, &frame, 2) == VHRC_CAN_ERR_OVERFLOW);
    CHECK(f.port.rx_count == 2 && f.port.received_pdus == 2);
    fault_blocks_dispatch(&f, VHRC_CAN_ERR_OVERFLOW);
    test_cases++;
}

static void test_routes_unknown_ids_and_malformed_frame(void)
{
    fixture f;
    uint8_t byte = 9, other_address[6] = {2, 0, 0, 0, 0, 9};
    initialize(&f, 0, 0);
    CHECK(rcp_port_send_to(&f.port, other_address, &byte, 1) == VHRC_CAN_ERR_ARGUMENT);
    fault_blocks_dispatch(&f, VHRC_CAN_ERR_ARGUMENT);
    initialize(&f, 0, 0);
    CHECK(rcp_port_send_to(&f.port, RCP_MAC_BROADCAST, &byte, 1) == VHRC_CAN_ERR_ARGUMENT);
    fault_blocks_dispatch(&f, VHRC_CAN_ERR_ARGUMENT);
    memset(&f, 0, sizeof f);
    f.driver.acceptance = 1;
    vhrc_rcp_can_config c = configuration(&f, 0);
    c.discovery_to_peer = 1;
    CHECK(vhrc_rcp_can_port_init(&f.port, &c, 0) == VHRC_CAN_OK);
    CHECK(rcp_port_send_to(&f.port, RCP_MAC_BROADCAST, &byte, 1) == 1);
    CHECK(f.port.tx_count == 1 && !f.port.fault);
    vhrc_can_frame frame = single_frame(&f, 2);
    frame.id++;
    frame.len = 9; /* Unknown IDs must not become this peer's malformed frame. */
    CHECK(vhrc_rcp_can_port_receive(&f.port, &frame, 1) == VHRC_CAN_IGNORED);
    frame = single_frame(&f, 2);
    frame.flags |= VHRC_CAN_EXTENDED;
    CHECK(vhrc_rcp_can_port_receive(&f.port, &frame, 2) == VHRC_CAN_IGNORED);
    CHECK(!f.port.fault && !f.port.rx_count);
    frame = single_frame(&f, 2);
    frame.len = 0;
    CHECK(vhrc_rcp_can_port_receive(&f.port, &frame, 3) == VHRC_CAN_ERR_FRAME);
    fault_blocks_dispatch(&f, VHRC_CAN_ERR_FRAME);
    test_cases++;
}

static void test_pdu_length_error_latches(void)
{
    fixture f;
    uint8_t bytes[9] = {0};
    memset(&f, 0, sizeof f);
    f.driver.acceptance = 1;
    vhrc_rcp_can_config c = configuration(&f, 0);
    c.transport.max_pdu = 8;
    CHECK(vhrc_rcp_can_port_init(&f.port, &c, 0) == VHRC_CAN_OK);
    CHECK(rcp_port_send(&f.port, bytes, sizeof bytes) == VHRC_CAN_ERR_LENGTH);
    CHECK(f.port.accepted_pdus == 0 && f.port.tx_count == 0);
    fault_blocks_dispatch(&f, VHRC_CAN_ERR_LENGTH);
    test_cases++;
}

static void test_driver_failures_latch(void)
{
    fixture f;
    uint8_t byte = 1;
    initialize(&f, 0, 0);
    f.driver.acceptance = -1;
    CHECK(rcp_port_send(&f.port, &byte, 1) == 1);
    CHECK(vhrc_rcp_can_port_poll(&f.port, 0) == VHRC_CAN_ERR_DRIVER);
    CHECK(f.driver.count == 0 && f.port.completed_pdus == 0);
    fault_blocks_dispatch(&f, VHRC_CAN_ERR_DRIVER);
    initialize(&f, 0, 0);
    CHECK(rcp_port_send(&f.port, &byte, 1) == 1);
    CHECK(vhrc_rcp_can_port_poll(&f.port, 0) == VHRC_CAN_OK);
    CHECK(vhrc_rcp_can_port_tx_complete(&f.port, f.driver.frames[0].token, 0, 1) == VHRC_CAN_ERR_DRIVER);
    CHECK(f.port.completed_pdus == 0);
    fault_blocks_dispatch(&f, VHRC_CAN_ERR_DRIVER);
    test_cases++;
}

static void test_busy_and_missing_completion_timeouts(void)
{
    fixture f;
    uint8_t byte = 1;
    for (int accepted = 0; accepted <= 1; accepted++) {
        initialize(&f, 0, 0);
        f.driver.acceptance = accepted;
        vhrc_can_frame frame = single_frame(&f, 8);
        CHECK(vhrc_rcp_can_port_receive(&f.port, &frame, 0) == VHRC_CAN_OK);
        CHECK(rcp_port_send(&f.port, &byte, 1) == 1);
        CHECK(vhrc_rcp_can_port_poll(&f.port, 0) == (accepted ? VHRC_CAN_OK : VHRC_CAN_BUSY));
        CHECK(!f.port.fault && f.port.completed_pdus == 0);
        CHECK(vhrc_rcp_can_port_poll(&f.port, 999) == VHRC_CAN_BUSY);
        CHECK(vhrc_rcp_can_port_poll(&f.port, 1000) == VHRC_CAN_ERR_TIMEOUT);
        CHECK(f.port.rx_count == 1); /* A previously complete PDU is gated too. */
        fault_blocks_dispatch(&f, VHRC_CAN_ERR_TIMEOUT);
        if (accepted) {
            CHECK(vhrc_rcp_can_port_tx_complete(&f.port, f.driver.frames[0].token, 1, 1001)
                  == VHRC_CAN_ERR_TIMEOUT);
            CHECK(f.port.fault_count == 1 && f.port.completed_pdus == 0);
        }
    }
    test_cases++;
}

static void test_rx_timeout_is_not_hidden_by_later_frame_status(void)
{
    for (int unknown_id = 0; unknown_id <= 1; unknown_id++) {
        fixture f;
        initialize(&f, 0, 0);
        vhrc_can_frame first = single_frame(&f, 0);
        unsigned length = VHRC_CAN_TRANSPORT_MAX_PDU < 100 ? VHRC_CAN_TRANSPORT_MAX_PDU : 100;
        first.len = 64;
        first.data[0] = (uint8_t)(0x10u | (length >> 8));
        first.data[1] = (uint8_t)length;
        CHECK(vhrc_rcp_can_port_receive(&f.port, &first, 0) == VHRC_CAN_OK);
        CHECK(vhrc_rcp_can_port_poll(&f.port, 0) == VHRC_CAN_OK);
        CHECK(f.driver.count == 1 && f.driver.frames[0].frame.data[0] == 0x30);
        CHECK(vhrc_rcp_can_port_tx_complete(&f.port, f.driver.frames[0].token, 1, 1) == VHRC_CAN_OK);
        vhrc_can_frame later = single_frame(&f, 0x77);
        if (unknown_id) later.id++;
        /* The core may parse a valid SF or return IGNORED after emitting its
         * timeout event. The wrapper must still reject further dispatch. */
        CHECK(vhrc_rcp_can_port_receive(&f.port, &later, 1001) == VHRC_CAN_ERR_TIMEOUT);
        CHECK(f.port.received_pdus == 0 && f.port.rx_count == 0);
        fault_blocks_dispatch(&f, VHRC_CAN_ERR_TIMEOUT);
    }
    test_cases++;
}

static void test_reset_discards_queues_and_ignores_old_completion(void)
{
    fixture f;
    uint8_t byte = 1, output[2];
    initialize(&f, 0, 0);
    vhrc_can_frame frame = single_frame(&f, 9);
    CHECK(vhrc_rcp_can_port_receive(&f.port, &frame, 0) == VHRC_CAN_OK);
    CHECK(rcp_port_send(&f.port, &byte, 1) == 1);
    CHECK(rcp_port_send(&f.port, &byte, 1) == 1);
    CHECK(vhrc_rcp_can_port_poll(&f.port, 0) == VHRC_CAN_OK);
    uint64_t old = f.driver.frames[0].token;
    f.driver.consumed = f.driver.count; /* Owner cancelled/drained old mock work. */
    CHECK(vhrc_rcp_can_port_reset(&f.port, 10) == VHRC_CAN_OK);
    CHECK(!f.port.fault && !f.port.tx_active && !f.port.tx_count && !f.port.rx_count);
    CHECK(vhrc_rcp_can_port_read(&f.port, output, sizeof output) == 0);
    CHECK(vhrc_rcp_can_port_tx_complete(&f.port, old, 1, 10) == VHRC_CAN_IGNORED);
    CHECK(rcp_port_send(&f.port, &byte, 1) == 1);
    CHECK(vhrc_rcp_can_port_poll(&f.port, 11) == VHRC_CAN_OK);
    uint64_t current = f.driver.frames[1].token;
    CHECK(current != old && f.port.tx_active);
    CHECK(vhrc_rcp_can_port_tx_complete(&f.port, old, 0, 12) == VHRC_CAN_IGNORED);
    CHECK(!f.port.fault && f.port.tx_active && f.port.completed_pdus == 0);
    CHECK(vhrc_rcp_can_port_tx_complete(&f.port, current, 1, 13) == VHRC_CAN_OK);
    CHECK(f.port.completed_pdus == 1 && !f.port.tx_active);
    CHECK(vhrc_rcp_can_port_tx_complete(&f.port, current, 1, 14) == VHRC_CAN_IGNORED);
    CHECK(f.port.completed_pdus == 1 && !f.port.fault);
    test_cases++;
}

static void test_clock_boundaries(void)
{
    fixture f;
    initialize(&f, 0, 10);
    CHECK(rcp_port_now_ns(&f.port) == 10000);
    CHECK(vhrc_rcp_can_port_poll(&f.port, 9) == VHRC_CAN_ERR_CLOCK);
    CHECK(rcp_port_now_ns(&f.port) == 10000);
    fault_blocks_dispatch(&f, VHRC_CAN_ERR_CLOCK);
    CHECK(vhrc_rcp_can_port_reset(&f.port, 9) == VHRC_CAN_ERR_ARGUMENT);
    CHECK(vhrc_rcp_can_port_reset(&f.port, 11) == VHRC_CAN_OK);
    CHECK(rcp_port_now_ns(&f.port) == 11000 && !f.port.fault);
    initialize(&f, 0, UINT64_MAX / 1000u);
    CHECK(rcp_port_now_ns(&f.port) == (UINT64_MAX / 1000u) * 1000u);
    CHECK(vhrc_rcp_can_port_poll(&f.port, UINT64_MAX / 1000u + 1) == VHRC_CAN_ERR_CLOCK);
    fault_blocks_dispatch(&f, VHRC_CAN_ERR_CLOCK);
    test_cases++;
}

static void test_misconfiguration_rejected(void)
{
    fixture f;
    for (unsigned variant = 0; variant < 17; variant++) {
        memset(&f, 0, sizeof f);
        vhrc_rcp_can_config c = configuration(&f, 0);
        uint64_t now = 0;
        switch (variant) {
        case 0: c.send_frame = NULL; break;
        case 1: c.tx_slots = NULL; break;
        case 2: c.rx_slots = NULL; break;
        case 3: c.tx_capacity = 0; break;
        case 4: c.rx_capacity = 257; break;
        case 5: memset(c.local_address, 0, 6); break;
        case 6: c.peer_address[0] = 1; break;
        case 7: memcpy(c.peer_address, c.local_address, 6); break;
        case 8: c.discovery_to_peer = 2; break;
        case 9: c.transport.tx_id = c.transport.rx_id; break;
        case 10: c.transport.tx_id = 0x800; break;
        case 11: c.transport.max_pdu = 0; break;
        case 12: c.transport.rx_stmin = 0x80; break;
        case 13: c.transport.send_timeout_us = 0; break;
        case 14: c.transport.rx_stmin = 1; c.transport.cf_timeout_us = 1000; break;
        case 15: c.transport.extended = 2; break;
        default: now = UINT64_MAX / 1000u + 1; break;
        }
        CHECK(vhrc_rcp_can_port_init(&f.port, &c, now) == VHRC_CAN_ERR_ARGUMENT);
        CHECK(!f.port.initialized);
    }
    vhrc_rcp_can_config c = configuration(&f, 0);
    CHECK(vhrc_rcp_can_port_init(NULL, &c, 0) == VHRC_CAN_ERR_ARGUMENT);
    CHECK(vhrc_rcp_can_port_init(&f.port, NULL, 0) == VHRC_CAN_ERR_ARGUMENT);
    CHECK(rcp_port_now_ns(NULL) == 0);
    test_cases++;
}

int main(void)
{
    test_complete_pdus_fifo_and_short_buffer();
    test_tx_queue_overflow_latches();
    test_rx_overflow_blocks_already_queued_dispatch();
    test_routes_unknown_ids_and_malformed_frame();
    test_pdu_length_error_latches();
    test_driver_failures_latch();
    test_busy_and_missing_completion_timeouts();
    test_rx_timeout_is_not_hidden_by_later_frame_status();
    test_reset_discards_queues_and_ignores_old_completion();
    test_clock_boundaries();
    test_misconfiguration_rejected();
    printf("{\"status\":\"PORT_BOUNDARIES_CHECKED\",\"checks\":%u,\"test_cases\":%u,"
           "\"max_pdu_tested\":%u,\"hardware_tested\":false,"
           "\"fault_latches_gate_dispatch\":true}\n",
           checks, test_cases, (unsigned)VHRC_CAN_TRANSPORT_MAX_PDU);
    return 0;
}

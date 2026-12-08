#include "vhrc_can_transport.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static unsigned checks;
#define CHECK(expr) do { ++checks; if (!(expr)) { \
    fprintf(stderr, "check failed at line %d: %s\n", __LINE__, #expr); exit(1); \
} } while (0)

typedef struct {
    vhrc_can_frame frame;
    uint64_t token, submitted_us;
} sent_frame;

typedef struct {
    vhrc_can_transport link;
    sent_frame sent[128];
    unsigned sent_count, completed_count;
    uint8_t pdu[VHRC_CAN_TRANSPORT_MAX_PDU];
    size_t pdu_length;
    unsigned received, tx_ok, tx_errors, rx_errors, link_errors;
    int last_error, driver_mode, reply_in_callback, callback_submit_result;
} endpoint;

static int send_frame(void *context, const vhrc_can_frame *frame, uint64_t token)
{
    endpoint *e = context;
    if (e->driver_mode) return e->driver_mode > 0 ? 0 : -1;
    CHECK(e->sent_count < sizeof e->sent / sizeof e->sent[0]);
    CHECK(vhrc_can_fd_length_to_dlc(frame->len) >= 0);
    CHECK(frame->flags & VHRC_CAN_FD);
    sent_frame *s = &e->sent[e->sent_count++];
    s->frame = *frame;
    s->token = token;
    s->submitted_us = e->link.now_us;
    return 1;
}

static void on_pdu(void *context, const uint8_t *pdu, size_t length)
{
    endpoint *e = context;
    CHECK(length && length <= sizeof e->pdu);
    ++e->received;
    e->pdu_length = length;
    memcpy(e->pdu, pdu, length);
    if (e->reply_in_callback) {
        e->reply_in_callback = 0;
        e->callback_submit_result = vhrc_can_transport_submit(
            &e->link, pdu, length, e->link.now_us);
    }
}

static void on_event(void *context, enum vhrc_can_event kind, int status)
{
    endpoint *e = context;
    if (kind == VHRC_CAN_TX_RESULT) {
        if (status == VHRC_CAN_OK) ++e->tx_ok;
        else ++e->tx_errors;
    } else if (kind == VHRC_CAN_RX_ERROR) ++e->rx_errors;
    else if (kind == VHRC_CAN_LINK_ERROR) ++e->link_errors;
    if (status < 0) e->last_error = status;
}

static vhrc_can_config configuration(void)
{
    vhrc_can_config c;
    memset(&c, 0, sizeof c);
    c.tx_id = 0x700;
    c.rx_id = 0x708;
    c.max_pdu = VHRC_CAN_TRANSPORT_MAX_PDU;
    c.rx_block_size = 3;
    c.wait_frame_limit = 2;
    c.pad_byte = 0xcc;
    c.check_padding = 1;
    c.send_timeout_us = 1000000;
    c.fc_timeout_us = 1000000;
    c.cf_timeout_us = 1000000;
    return c;
}

static void init(endpoint *e, vhrc_can_config c, uint64_t now)
{
    memset(e, 0, sizeof *e);
    vhrc_can_callbacks callbacks = {e, send_frame, on_pdu, on_event};
    CHECK(vhrc_can_transport_init(&e->link, &c, &callbacks, now) == VHRC_CAN_OK);
}

static vhrc_can_frame frame_for(endpoint *e, unsigned length, uint8_t pci)
{
    vhrc_can_frame f;
    memset(&f, 0, sizeof f);
    memset(f.data, e->link.config.pad_byte, sizeof f.data);
    f.id = e->link.config.rx_id;
    f.flags = (uint8_t)(VHRC_CAN_FD | (e->link.config.extended ? VHRC_CAN_EXTENDED : 0));
    f.len = (uint8_t)length;
    f.data[0] = pci;
    return f;
}

static void complete_last(endpoint *e, uint64_t now)
{
    CHECK(e->completed_count < e->sent_count);
    sent_frame *s = &e->sent[e->completed_count++];
    CHECK(vhrc_can_transport_tx_complete(&e->link, s->token, 1, now) == VHRC_CAN_OK);
}

static vhrc_can_frame first_frame(endpoint *e, unsigned length)
{
    vhrc_can_frame f = frame_for(e, 64, (uint8_t)(0x10u | (length >> 8)));
    f.data[1] = (uint8_t)length;
    for (unsigned i = 0; i < 62; ++i) f.data[i + 2] = (uint8_t)i;
    return f;
}

static void feed_fc(endpoint *e, unsigned status, unsigned bs, unsigned stmin, uint64_t now)
{
    vhrc_can_frame f = frame_for(e, 3, (uint8_t)(0x30u | status));
    f.data[1] = (uint8_t)bs; f.data[2] = (uint8_t)stmin;
    CHECK(vhrc_can_transport_receive(&e->link, &f, now) == VHRC_CAN_OK);
}

static void accept_ff(endpoint *e, unsigned length, uint64_t now)
{
    vhrc_can_frame f = first_frame(e, length);
    CHECK(vhrc_can_transport_receive(&e->link, &f, now) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&e->link, now) == VHRC_CAN_OK);
    CHECK(e->sent[e->sent_count - 1].frame.data[0] == 0x30);
    complete_last(e, now);
}

static void test_config_and_dlc(void)
{
    static const unsigned sizes[] = {0,1,2,3,4,5,6,7,8,12,16,20,24,32,48,64};
    for (unsigned d = 0; d < 16; ++d) {
        CHECK(vhrc_can_fd_dlc_to_length(d) == (int)sizes[d]);
        CHECK(vhrc_can_fd_length_to_dlc(sizes[d]) == (int)d);
    }
    CHECK(vhrc_can_fd_dlc_to_length(16) == -1);
    CHECK(vhrc_can_fd_length_to_dlc(9) == -1);
    CHECK(vhrc_can_fd_length_to_dlc(65) == -1);
    endpoint e; vhrc_can_config c = configuration();
    vhrc_can_callbacks cb = {&e, send_frame, on_pdu, on_event};
    c.tx_id = 0x800;
    CHECK(vhrc_can_transport_init(&e.link, &c, &cb, 0) == VHRC_CAN_ERR_ARGUMENT);
    c.extended = 1; c.tx_id = 0x1fffffffu; init(&e, c, 0);
    c.tx_id = 0x20000000u;
    CHECK(vhrc_can_transport_init(&e.link, &c, &cb, 0) == VHRC_CAN_ERR_ARGUMENT);
    c = configuration(); c.rx_id = c.tx_id;
    CHECK(vhrc_can_transport_init(&e.link, &c, &cb, 0) == VHRC_CAN_ERR_ARGUMENT);
    c = configuration(); c.rx_stmin = 0x80;
    CHECK(vhrc_can_transport_init(&e.link, &c, &cb, 0) == VHRC_CAN_ERR_ARGUMENT);
    c = configuration(); c.max_pdu = 0;
    CHECK(vhrc_can_transport_init(&e.link, &c, &cb, 0) == VHRC_CAN_ERR_ARGUMENT);
    c = configuration(); init(&e, c, 0);
    uint8_t x = 1;
    CHECK(vhrc_can_transport_submit(&e.link, &x, 0, 0) == VHRC_CAN_ERR_LENGTH);
    CHECK(vhrc_can_transport_submit(&e.link, &x, (size_t)c.max_pdu + 1, 0) == VHRC_CAN_ERR_LENGTH);
    CHECK(vhrc_can_transport_submit(&e.link, NULL, 1, 0) == VHRC_CAN_ERR_LENGTH);
}

/* Independently authored PCI vectors: ISO-TP nibble/escape encodings; expected
 * wire bytes below are not generated by a second copy of the implementation. */
static void test_single_frame_vectors(void)
{
    static const unsigned lengths[] = {1,7,8,10,62};
    static const unsigned wire_sizes[] = {2,8,12,12,64};
    endpoint e;
    for (unsigned k = 0; k < sizeof lengths / sizeof lengths[0]; ++k) {
        init(&e, configuration(), 0);
        uint8_t bytes[62];
        for (unsigned i = 0; i < sizeof bytes; ++i) bytes[i] = (uint8_t)(0x40u + i);
        CHECK(vhrc_can_transport_submit(&e.link, bytes, lengths[k], 0) == VHRC_CAN_OK);
        memset(bytes, 0xa5, sizeof bytes); /* Caller lifetime ended after submit. */
        CHECK(vhrc_can_transport_submit(&e.link, bytes, 1, 0) == VHRC_CAN_BUSY);
        CHECK(vhrc_can_transport_poll(&e.link, 0) == VHRC_CAN_OK);
        CHECK(e.tx_ok == 0 && e.sent_count == 1);
        const vhrc_can_frame *f = &e.sent[0].frame;
        CHECK(f->len == wire_sizes[k]);
        unsigned offset = lengths[k] <= 7 ? 1u : 2u;
        CHECK(f->data[0] == (offset == 1 ? lengths[k] : 0));
        if (offset == 2) CHECK(f->data[1] == lengths[k]);
        for (unsigned i = 0; i < lengths[k]; ++i) CHECK(f->data[offset+i] == 0x40u+i);
        for (unsigned i = offset+lengths[k]; i < f->len; ++i) CHECK(f->data[i] == 0xcc);
        complete_last(&e, 10);
        CHECK(e.tx_ok == 1);
        CHECK(vhrc_can_transport_tx_complete(&e.link, e.sent[0].token, 1, 10) == VHRC_CAN_IGNORED);
    }
}

static void test_independent_rx_vector(void)
{
    endpoint e; vhrc_can_config c = configuration(); c.rx_stmin = 0xf1;
    init(&e, c, 0);
    vhrc_can_frame f = first_frame(&e, 100);
    CHECK(f.data[0] == 0x10 && f.data[1] == 0x64);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 0) == VHRC_CAN_OK);
    CHECK(e.received == 0);
    CHECK(vhrc_can_transport_poll(&e.link, 0) == VHRC_CAN_OK);
    CHECK(e.sent[0].frame.len == 3);
    CHECK(e.sent[0].frame.data[0] == 0x30 && e.sent[0].frame.data[1] == 3 &&
          e.sent[0].frame.data[2] == 0xf1);
    complete_last(&e, 10);
    f = frame_for(&e, 48, 0x21);
    for (unsigned i = 0; i < 38; ++i) f.data[i+1] = (uint8_t)(62+i);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 20) == VHRC_CAN_OK);
    CHECK(e.received == 1 && e.pdu_length == 100);
    for (unsigned i = 0; i < 100; ++i) CHECK(e.pdu[i] == i);
}

static void test_early_fc_and_stmin(void)
{
    static const unsigned encoded[] = {0,0xf1,0xf9,0x7f,0x80};
    static const uint64_t gaps[] = {0,100,900,127000,127000};
    for (unsigned k = 0; k < sizeof encoded / sizeof encoded[0]; ++k) {
        endpoint e; init(&e, configuration(), 0);
        uint8_t data[130] = {0};
        CHECK(vhrc_can_transport_submit(&e.link, data, sizeof data, 0) == VHRC_CAN_OK);
        CHECK(vhrc_can_transport_poll(&e.link, 0) == VHRC_CAN_OK);
        CHECK(e.sent[0].frame.data[0] == 0x10 && e.sent[0].frame.data[1] == 0x82);
        feed_fc(&e, 0, 1, encoded[k], 1); /* FC before delayed driver completion. */
        CHECK(vhrc_can_transport_poll(&e.link, 1) == VHRC_CAN_BUSY);
        CHECK(e.sent_count == 1);
        complete_last(&e, 10);
        CHECK(vhrc_can_transport_poll(&e.link, 10) == VHRC_CAN_OK);
        CHECK(e.sent_count == 2 && e.sent[1].frame.data[0] == 0x21);
        feed_fc(&e, 0, 1, encoded[k], 11); /* Next block's FC can also arrive early. */
        complete_last(&e, 20);
        if (gaps[k]) {
            CHECK(vhrc_can_transport_poll(&e.link, 20+gaps[k]-1) == VHRC_CAN_OK);
            CHECK(e.sent_count == 2);
        }
        CHECK(vhrc_can_transport_poll(&e.link, 20+gaps[k]) == VHRC_CAN_OK);
        CHECK(e.sent_count == 3 && e.sent[2].frame.data[0] == 0x22);
        CHECK(e.sent[2].frame.len == 6);
        CHECK(e.tx_ok == 0);
        complete_last(&e, 21+gaps[k]);
        CHECK(e.tx_ok == 1);
    }
}

static void bus_step(endpoint *source, endpoint *dest, uint64_t *now)
{
    int rc = vhrc_can_transport_poll(&source->link, *now);
    CHECK(rc == VHRC_CAN_OK || rc == VHRC_CAN_BUSY);
    if (source->completed_count < source->sent_count) {
        sent_frame f = source->sent[source->completed_count];
        *now += 10;
        complete_last(source, *now);
        CHECK(vhrc_can_transport_receive(&dest->link, &f.frame, *now) >= 0);
    }
    *now += 100;
}

static void test_roundtrips(void)
{
    endpoint a, b;
    uint8_t p[VHRC_CAN_TRANSPORT_MAX_PDU], q[VHRC_CAN_TRANSPORT_MAX_PDU];
    for (unsigned i = 0; i < sizeof p; ++i) { p[i] = (uint8_t)(i*73u+9u); q[i] = (uint8_t)(~p[i]); }
    /* Every admitted PDU length exercises all rounding/tail cases. */
    for (unsigned n = 1; n <= VHRC_CAN_TRANSPORT_MAX_PDU; ++n) {
        vhrc_can_config ca = configuration(), cb;
        ca.rx_block_size = (uint8_t)(n % 5); ca.rx_stmin = n % 2 ? 0 : 0xf1;
        if (n % 3 == 0) { ca.extended = 1; ca.tx_id = 0x18da01f1; ca.rx_id = 0x18daf101; }
        cb = ca; cb.tx_id = ca.rx_id; cb.rx_id = ca.tx_id;
        init(&a, ca, 0); init(&b, cb, 0);
        CHECK(vhrc_can_transport_submit(&a.link, p, n, 0) == VHRC_CAN_OK);
        int bidirectional = n == 63 || n == 1500 || n == 1000;
        if (bidirectional) CHECK(vhrc_can_transport_submit(&b.link, q, n, 0) == VHRC_CAN_OK);
        uint64_t now = 0;
        for (unsigned iterations = 0; iterations < 1000 && (!a.tx_ok || !b.received ||
                (bidirectional && (!b.tx_ok || !a.received))); ++iterations) {
            bus_step(&a, &b, &now); bus_step(&b, &a, &now);
        }
        CHECK(a.tx_ok == 1 && b.received == 1 && b.pdu_length == n);
        CHECK(memcmp(b.pdu, p, n) == 0);
        CHECK(!a.tx_errors && !a.rx_errors && !b.tx_errors && !b.rx_errors);
        if (bidirectional) CHECK(b.tx_ok == 1 && a.received == 1 && memcmp(a.pdu, q, n) == 0);
        if (n == 1500) {
            CHECK(a.sent[0].frame.data[0] == 0x15 && a.sent[0].frame.data[1] == 0xdc);
            unsigned cf_count = 0;
            for (unsigned i = 0; i < a.sent_count; ++i)
                if ((a.sent[i].frame.data[0] >> 4) == 2) {
                    ++cf_count; CHECK((a.sent[i].frame.data[0] & 15u) == (cf_count & 15u));
                }
            CHECK(cf_count == 23); /* 62 + 22*63 + 52 = 1500. */
        }
    }
}

static void test_poison_loss_sequence_and_restart(void)
{
    endpoint e; init(&e, configuration(), 0);
    memset(e.link.rx_data, 0xa5, sizeof e.link.rx_data);
    accept_ff(&e, 200, 0);
    vhrc_can_frame f = frame_for(&e, 64, 0x22); /* Missing CF1. */
    CHECK(vhrc_can_transport_receive(&e.link, &f, 1) == VHRC_CAN_ERR_SEQUENCE);
    CHECK(e.received == 0 && e.rx_errors == 1);
    f.data[0] = 0x21;
    CHECK(vhrc_can_transport_receive(&e.link, &f, 2) == VHRC_CAN_IGNORED);
    CHECK(e.received == 0);
    accept_ff(&e, 200, 3);
    f = frame_for(&e, 64, 0x21);
    memset(f.data+1, 0x17, 63);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 4) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 5) == VHRC_CAN_ERR_SEQUENCE); /* Replay CF. */
    CHECK(e.received == 0);
    accept_ff(&e, 100, 6);
    CHECK(vhrc_can_transport_poll(&e.link, 1000006) == VHRC_CAN_ERR_TIMEOUT);
    CHECK(e.received == 0);
    f = frame_for(&e, 48, 0x21);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 1000007) == VHRC_CAN_IGNORED);
    f = frame_for(&e, 3, 0x02); f.data[1] = 0x31; f.data[2] = 0x32;
    CHECK(vhrc_can_transport_receive(&e.link, &f, 1000008) == VHRC_CAN_OK);
    CHECK(e.received == 1 && e.pdu_length == 2 && e.pdu[0] == 0x31 && e.pdu[1] == 0x32);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 1000009) == VHRC_CAN_OK);
    CHECK(e.received == 2); /* SF replay is indistinguishable; no at-most-once claim. */
    accept_ff(&e, 100, 1000010);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 1000011) == VHRC_CAN_OK);
    CHECK(e.last_error == VHRC_CAN_ERR_INTERRUPTED && e.received == 3);
    accept_ff(&e, 100, 1000012);
    CHECK(vhrc_can_transport_reset(&e.link, 1000013) == VHRC_CAN_OK);
    f = frame_for(&e, 48, 0x21);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 1000014) == VHRC_CAN_IGNORED);
    CHECK(e.received == 3);
}

static void test_malformed_and_capacity(void)
{
    endpoint e; init(&e, configuration(), 0);
    vhrc_can_frame f = frame_for(&e, 12, 0x09);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 0) == VHRC_CAN_ERR_FRAME);
    f = frame_for(&e, 8, 0);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 0) == VHRC_CAN_ERR_FRAME);
    f = frame_for(&e, 9, 0x01);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 0) == VHRC_CAN_ERR_FRAME);
    f = first_frame(&e, 62);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 0) == VHRC_CAN_ERR_FRAME);
    f = first_frame(&e, 100); f.len = 48;
    CHECK(vhrc_can_transport_receive(&e.link, &f, 0) == VHRC_CAN_ERR_FRAME);
    f = frame_for(&e, 2, 1); f.id++;
    CHECK(vhrc_can_transport_receive(&e.link, &f, 0) == VHRC_CAN_IGNORED);
    f.id--; f.flags = 0;
    CHECK(vhrc_can_transport_receive(&e.link, &f, 0) == VHRC_CAN_ERR_FRAME);
    f = frame_for(&e, 12, 0); f.data[1] = 8; f.data[10] = 0;
    CHECK(vhrc_can_transport_receive(&e.link, &f, 0) == VHRC_CAN_ERR_FRAME);
    accept_ff(&e, 200, 1); f = frame_for(&e, 48, 0x21);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 2) == VHRC_CAN_ERR_FRAME);
    CHECK(e.received == 0);
    vhrc_can_config c = configuration(); c.max_pdu = 80; init(&e, c, 0);
    f = first_frame(&e, 100);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 0) == VHRC_CAN_ERR_OVERFLOW);
    CHECK(vhrc_can_transport_poll(&e.link, 0) == VHRC_CAN_OK);
    CHECK(e.sent[0].frame.data[0] == 0x32 && e.received == 0);
    complete_last(&e, 1);
    f = first_frame(&e, 0); f.data[2] = 0; f.data[3] = 0; f.data[4] = 0x10; f.data[5] = 0;
    CHECK(vhrc_can_transport_receive(&e.link, &f, 2) == VHRC_CAN_ERR_OVERFLOW);
    CHECK(vhrc_can_transport_poll(&e.link, 2) == VHRC_CAN_OK);
    CHECK(e.sent[1].frame.data[0] == 0x32);
}

static void start_tx_ff(endpoint *e)
{
    init(e, configuration(), 0);
    uint8_t bytes[100] = {0};
    CHECK(vhrc_can_transport_submit(&e->link, bytes, sizeof bytes, 0) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&e->link, 0) == VHRC_CAN_OK);
    complete_last(e, 1);
}

static void test_fc_errors_and_timeouts(void)
{
    endpoint e; start_tx_ff(&e);
    feed_fc(&e, 1, 0, 0, 2); feed_fc(&e, 1, 0, 0, 3);
    vhrc_can_frame f = frame_for(&e, 3, 0x31); f.data[1] = f.data[2] = 0;
    CHECK(vhrc_can_transport_receive(&e.link, &f, 4) == VHRC_CAN_ERR_WAIT);
    CHECK(e.tx_errors == 1 && !e.tx_ok);
    start_tx_ff(&e); f = frame_for(&e, 3, 0x32);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 2) == VHRC_CAN_ERR_OVERFLOW);
    CHECK(e.tx_errors == 1);
    start_tx_ff(&e); f = frame_for(&e, 3, 0x33);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 2) == VHRC_CAN_ERR_FLOW);
    start_tx_ff(&e); f = frame_for(&e, 2, 0x30);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 2) == VHRC_CAN_ERR_FRAME);
    start_tx_ff(&e);
    CHECK(vhrc_can_transport_poll(&e.link, 1000000) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&e.link, 1000001) == VHRC_CAN_ERR_TIMEOUT);
    f = frame_for(&e, 3, 0x30);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 1000002) == VHRC_CAN_IGNORED);
    CHECK(e.tx_errors == 1 && e.sent_count == 1 && e.tx_ok == 0);

    /* RX N_Cr starts at CTS completion, not while its driver send is pending.
     * Different timeout values make an incorrect acceptance-based start visible. */
    vhrc_can_config c = configuration();
    c.send_timeout_us = 1000; c.cf_timeout_us = 100;
    init(&e, c, 0); f = first_frame(&e, 200);
    CHECK(vhrc_can_transport_receive(&e.link, &f, 0) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&e.link, 0) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&e.link, 100) == VHRC_CAN_BUSY);
    CHECK(e.rx_errors == 0);
    complete_last(&e, 200);
    CHECK(vhrc_can_transport_poll(&e.link, 299) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&e.link, 300) == VHRC_CAN_ERR_TIMEOUT);
    CHECK(e.rx_errors == 1);
}

static void test_driver_reset_clock_and_callback(void)
{
    endpoint e; uint8_t data[4] = {1,2,3,4};
    init(&e, configuration(), 0); e.driver_mode = 1;
    CHECK(vhrc_can_transport_submit(&e.link, data, sizeof data, 0) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&e.link, 0) == VHRC_CAN_BUSY);
    CHECK(vhrc_can_transport_poll(&e.link, 1000000) == VHRC_CAN_ERR_TIMEOUT);
    CHECK(e.tx_errors == 1 && e.sent_count == 0 && e.link_errors == 0);
    init(&e, configuration(), 0);
    CHECK(vhrc_can_transport_submit(&e.link, data, sizeof data, 0) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&e.link, 0) == VHRC_CAN_OK);
    uint64_t old_token = e.sent[0].token;
    CHECK(vhrc_can_transport_poll(&e.link, 1000000) == VHRC_CAN_ERR_TIMEOUT);
    CHECK(e.link_errors == 1 && e.tx_errors == 1 && e.tx_ok == 0);
    CHECK(vhrc_can_transport_submit(&e.link, data, sizeof data, 1000000) == VHRC_CAN_ERR_FAULT);
    /* Mock driver cancels/drains its old item before the reset. */
    e.completed_count = e.sent_count;
    CHECK(vhrc_can_transport_reset(&e.link, 0) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_submit(&e.link, data, sizeof data, 0) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&e.link, 0) == VHRC_CAN_OK);
    CHECK(e.sent[1].token != old_token);
    CHECK(vhrc_can_transport_tx_complete(&e.link, old_token, 1, 0) == VHRC_CAN_IGNORED);
    CHECK(e.tx_ok == 0);
    complete_last(&e, 1); CHECK(e.tx_ok == 1);
    CHECK(vhrc_can_transport_poll(&e.link, 0) == VHRC_CAN_ERR_CLOCK);
    CHECK(vhrc_can_transport_reset(&e.link, UINT64_MAX-10) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_submit(&e.link, data, 1, UINT64_MAX-10) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&e.link, UINT64_MAX-10) == VHRC_CAN_OK);
    complete_last(&e, UINT64_MAX); CHECK(e.tx_ok == 2);
    init(&e, configuration(), 0); e.driver_mode = -1;
    CHECK(vhrc_can_transport_submit(&e.link, data, 1, 0) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&e.link, 0) == VHRC_CAN_ERR_DRIVER);
    CHECK(e.link_errors == 1 && e.tx_errors == 1);
    init(&e, configuration(), 0);
    CHECK(vhrc_can_transport_submit(&e.link, data, 1, 0) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&e.link, 0) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_tx_complete(&e.link, e.sent[0].token, 0, 1) == VHRC_CAN_ERR_DRIVER);
    CHECK(e.link_errors == 1 && e.tx_errors == 1);
    init(&e, configuration(), 0); e.reply_in_callback = 1;
    vhrc_can_frame f = frame_for(&e, 3, 2); f.data[1] = 0x55; f.data[2] = 0xaa;
    CHECK(vhrc_can_transport_receive(&e.link, &f, 0) == VHRC_CAN_OK);
    CHECK(e.callback_submit_result == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&e.link, 0) == VHRC_CAN_OK);
    CHECK(e.sent[0].frame.data[1] == 0x55 && e.sent[0].frame.data[2] == 0xaa);
    complete_last(&e, 1);
}

int main(void)
{
    test_config_and_dlc();
    test_single_frame_vectors();
    test_independent_rx_vector();
    test_early_fc_and_stmin();
    test_roundtrips();
    test_poison_loss_sequence_and_restart();
    test_malformed_and_capacity();
    test_fc_errors_and_timeouts();
    test_driver_reset_clock_and_callback();
    printf("{\"suite\":\"can_fd_isotp_transport\",\"checks\":%u,\"max_pdu\":%u,"
           "\"transport_bytes\":%zu,\"status\":\"PASS\",\"hardware_tested\":false,"
           "\"linux_isotp_interop_tested\":false}\n",
           checks, (unsigned)VHRC_CAN_TRANSPORT_MAX_PDU, sizeof(vhrc_can_transport));
    return 0;
}

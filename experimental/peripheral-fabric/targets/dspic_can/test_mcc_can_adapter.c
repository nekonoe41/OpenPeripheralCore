/* Host mocks linked against the REAL pinned MCC interface/type headers.
 * No SFR, fake xc.h, driver C source or physical CAN claim. */
#include "mcc_can_adapter.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef NDEBUG
#error "Tests require active checks"
#endif

static unsigned checks;
#define CHECK(condition) do { ++checks; if (!(condition)) { \
    fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
    exit(EXIT_FAILURE); } } while (0)

static struct {
    bool bus_off, has_rx;
    enum CAN_TX_FIFO_STATUS fifo;
    enum CAN_TX_MSG_REQUEST_STATUS result;
    struct CAN_MSG_OBJ rx, tx;
    uint8_t rx_bytes[64], tx_bytes[64];
    unsigned sends, receives, forbidden_calls, last_fifo;
} mock;

static bool bus_off(void) { return mock.bus_off; }
static void forbidden(void) { ++mock.forbidden_calls; }
static enum CAN_OP_MODE_STATUS forbidden_mode(enum CAN_OP_MODES mode)
{
    (void)mode;
    ++mock.forbidden_calls;
    return CAN_OP_MODE_REQUEST_FAIL;
}
static enum CAN_TX_FIFO_STATUS fifo_status(unsigned channel)
{
    mock.last_fifo = channel;
    return mock.fifo;
}
static enum CAN_TX_MSG_REQUEST_STATUS transmit(unsigned channel, struct CAN_MSG_OBJ *msg)
{
    ++mock.sends;
    mock.last_fifo = channel;
    mock.tx = *msg;
    int length = vhrc_can_fd_dlc_to_length(msg->field.dlc);
    CHECK(length >= 0);
    memcpy(mock.tx_bytes, msg->data, (size_t)length);
    mock.tx.data = mock.tx_bytes;
    /* The non-const MCC signature must not expose transport-owned bytes. */
    if (length) msg->data[0] ^= 0xffu;
    return mock.result;
}
static bool receive(struct CAN_MSG_OBJ *msg)
{
    ++mock.receives;
    if (!mock.has_rx) return false;
    *msg = mock.rx;
    mock.has_rx = false;
    return true;
}
static const struct CAN_INTERFACE interface = {
    .Initialize = forbidden, .Deinitialize = forbidden,
    .OperationModeSet = forbidden_mode, .SleepMode = forbidden,
    .IsBusOff = bus_off, .Transmit = transmit,
    .TransmitFIFOStatusGet = fifo_status, .Receive = receive, .Tasks = forbidden
};

static void fresh(vhrc_mcc_can *a)
{
    memset(&mock, 0, sizeof mock);
    mock.fifo = CAN_TX_FIFO_AVAILABLE;
    mock.result = CAN_TX_MSG_REQUEST_SUCCESS;
    CHECK(vhrc_mcc_can_init(a, &interface, 7u) == VHRC_CAN_OK);
    CHECK(mock.forbidden_calls == 0);
}

static vhrc_can_frame sample(unsigned length, int extended, int brs)
{
    vhrc_can_frame f;
    memset(&f, 0, sizeof f);
    f.id = extended ? 0x1fffffffu : 0x7ffu;
    f.flags = (uint8_t)(VHRC_CAN_FD | (extended ? VHRC_CAN_EXTENDED : 0) |
                        (brs ? VHRC_CAN_BRS : 0));
    f.len = (uint8_t)length;
    for (unsigned i = 0; i < length; ++i) f.data[i] = (uint8_t)(i * 3u + 1u);
    return f;
}

static void queue_rx(const vhrc_can_frame *f)
{
    memset(&mock.rx, 0, sizeof mock.rx);
    mock.rx.msgId = f->id;
    mock.rx.field.idType = (f->flags & VHRC_CAN_EXTENDED) ? CAN_FRAME_EXT : CAN_FRAME_STD;
    mock.rx.field.frameType = CAN_FRAME_DATA;
    mock.rx.field.formatType = (f->flags & VHRC_CAN_FD) ? CAN_FD_FORMAT : CAN_2_0_FORMAT;
    mock.rx.field.brs = (f->flags & VHRC_CAN_BRS) ? CAN_BRS_MODE : CAN_NON_BRS_MODE;
    mock.rx.field.dlc = (unsigned)vhrc_can_fd_length_to_dlc(f->len);
    memcpy(mock.rx_bytes, f->data, f->len);
    mock.rx.data = mock.rx_bytes;
    mock.has_rx = true;
}

static void test_mapping_and_copy(void)
{
    vhrc_mcc_can a;
    fresh(&a);
    for (unsigned d = 0; d < 16; ++d) {
        vhrc_can_frame f = sample((unsigned)vhrc_can_fd_dlc_to_length(d), d & 1u, d & 2u);
        vhrc_can_frame original = f;
        CHECK(vhrc_mcc_can_send_frame(&a, &f, d + 1u) == 1);
        CHECK(mock.tx.msgId == f.id && mock.tx.field.dlc == d);
        CHECK(mock.tx.field.idType == ((f.flags & VHRC_CAN_EXTENDED) != 0));
        CHECK(mock.tx.field.frameType == CAN_FRAME_DATA && mock.tx.field.formatType == CAN_FD_FORMAT);
        CHECK(mock.tx.field.brs == ((f.flags & VHRC_CAN_BRS) != 0));
        CHECK(mock.last_fifo == 7u && memcmp(mock.tx_bytes, f.data, f.len) == 0);
        CHECK(memcmp(&original, &f, sizeof f) == 0);
        CHECK(vhrc_mcc_can_send_frame(&a, &f, d + 2u) == 0);
        int done = -1;
        CHECK(vhrc_mcc_can_take_completion(&a, d + 2u, 1, &done) == 0 && done == -1);
        CHECK(vhrc_mcc_can_health(&a) == VHRC_CAN_OK && a.pending);
        CHECK(vhrc_mcc_can_take_completion(&a, d + 1u, 1, &done) == 1 && done == 1);
        CHECK(vhrc_mcc_can_take_completion(&a, d + 1u, 1, &done) == 0);
        queue_rx(&f);
        vhrc_can_frame out;
        memset(&out, 0xa5, sizeof out);
        CHECK(vhrc_mcc_can_receive_one(&a, &out) == 1);
        CHECK(out.id == f.id && out.flags == f.flags && out.len == f.len);
        CHECK(memcmp(out.data, f.data, f.len) == 0);
        memset(mock.rx_bytes, 0xa5, sizeof mock.rx_bytes);
        CHECK(memcmp(out.data, f.data, f.len) == 0);
        vhrc_can_frame snapshot = out;
        CHECK(vhrc_mcc_can_receive_one(&a, &out) == 0);
        CHECK(memcmp(&out, &snapshot, sizeof out) == 0);
    }
    CHECK(mock.sends == 16u && mock.receives == 32u && mock.forbidden_calls == 0);
}

static void test_rejection_and_faults(void)
{
    vhrc_mcc_can a;
    vhrc_can_frame valid = sample(64, 0, 1);
    for (unsigned scenario = 0; scenario < 6; ++scenario) {
        fresh(&a);
        vhrc_can_frame bad = valid;
        if (scenario == 0) bad.len = 9;
        if (scenario == 1) bad.id = 0x800u;
        if (scenario == 2) bad.flags |= VHRC_CAN_ESI;
        if (scenario == 3) bad.flags &= (uint8_t)~VHRC_CAN_FD;
        if (scenario == 4) bad.flags |= 16u;
        if (scenario == 5) { bad.flags |= VHRC_CAN_EXTENDED; bad.id = 0x20000000u; }
        CHECK(vhrc_mcc_can_send_frame(&a, &bad, 1) < 0);
        CHECK(a.faulted && !a.pending && mock.sends == 0);
    }
    for (unsigned scenario = 0; scenario < 4; ++scenario) {
        fresh(&a);
        queue_rx(&valid);
        if (scenario == 0) mock.rx.data = NULL;
        if (scenario == 1) mock.rx.field.frameType = CAN_FRAME_RTR;
        if (scenario == 2) mock.rx.field.formatType = CAN_2_0_FORMAT;
        if (scenario == 3) mock.rx.msgId = 0x800u;
        vhrc_can_frame out, snapshot;
        memset(&out, 0xa5, sizeof out);
        snapshot = out;
        CHECK(vhrc_mcc_can_receive_one(&a, &out) < 0);
        CHECK(a.faulted && memcmp(&out, &snapshot, sizeof out) == 0);
    }
    for (unsigned status = 1; status <= 3; ++status) {
        fresh(&a);
        mock.result = (enum CAN_TX_MSG_REQUEST_STATUS)status;
        CHECK(vhrc_mcc_can_send_frame(&a, &valid, 1) < 0);
        CHECK(a.faulted && !a.pending && mock.sends == 1);
    }
    fresh(&a);
    mock.fifo = CAN_TX_FIFO_FULL;
    CHECK(vhrc_mcc_can_send_frame(&a, &valid, 1) == 0);
    CHECK(!a.faulted && !a.pending && mock.sends == 0);
    mock.fifo = CAN_TX_FIFO_AVAILABLE;
    CHECK(vhrc_mcc_can_send_frame(&a, &valid, 1) == 1);
    mock.bus_off = true;
    int done = -1;
    CHECK(vhrc_mcc_can_take_completion(&a, 1, 1, &done) == 1 && done == 0);
    CHECK(a.faulted && vhrc_mcc_can_reset_after_quiesce(&a) < 0);
    mock.bus_off = false;
    CHECK(vhrc_mcc_can_reset_after_quiesce(&a) == VHRC_CAN_OK);
    CHECK(vhrc_mcc_can_send_frame(&a, &valid, 2) == 1);
    CHECK(vhrc_mcc_can_report_fault(&a) < 0);
    CHECK(vhrc_mcc_can_receive_one(&a, &valid) < 0 && mock.receives == 0);
    CHECK(vhrc_mcc_can_take_completion(&a, 2, 1, &done) == 1 && done == 0);
    CHECK(vhrc_mcc_can_send_frame(&a, &valid, 3) < 0);
    CHECK(vhrc_mcc_can_reset_after_quiesce(&a) == VHRC_CAN_OK);
    CHECK(vhrc_mcc_can_send_frame(&a, &valid, 3) == 1);
    CHECK(vhrc_mcc_can_take_completion(&a, 3, 0, &done) == 1 && done == 0);
    CHECK(a.faulted && mock.forbidden_calls == 0);
}

typedef struct {
    vhrc_mcc_can adapter;
    vhrc_can_transport transport;
    unsigned deliveries, tx_results, link_errors;
    uint8_t pdu[128];
    size_t length;
    int last_tx;
} fixture;

static int send_transport(void *context, const vhrc_can_frame *f, uint64_t token)
{
    fixture *fxt = context;
    return vhrc_mcc_can_send_frame(&fxt->adapter, f, token);
}
static void deliver(void *context, const uint8_t *pdu, size_t length)
{
    fixture *fxt = context;
    CHECK(length <= sizeof fxt->pdu);
    memcpy(fxt->pdu, pdu, length);
    fxt->length = length;
    ++fxt->deliveries;
}
static void event(void *context, enum vhrc_can_event e, int status)
{
    fixture *fxt = context;
    if (e == VHRC_CAN_TX_RESULT) { ++fxt->tx_results; fxt->last_tx = status; }
    if (e == VHRC_CAN_LINK_ERROR) ++fxt->link_errors;
}
static int forward_completion(fixture *fxt, uint64_t token, int success, uint64_t now)
{
    int effective;
    int rc = vhrc_mcc_can_take_completion(&fxt->adapter, token, success, &effective);
    return rc == 1 ? vhrc_can_transport_tx_complete(&fxt->transport, token, effective, now) : rc;
}
static int forward_receive(fixture *fxt, const vhrc_can_frame *frame, uint64_t now)
{
    queue_rx(frame);
    vhrc_can_frame out;
    CHECK(vhrc_mcc_can_receive_one(&fxt->adapter, &out) == 1);
    return vhrc_can_transport_receive(&fxt->transport, &out, now);
}

static void test_transport_boundary(void)
{
    fixture fxt;
    memset(&fxt, 0, sizeof fxt);
    fresh(&fxt.adapter);
    vhrc_can_config config = {
        .tx_id = 0x100, .rx_id = 0x101, .brs = 1, .max_pdu = 128,
        .wait_frame_limit = 1, .send_timeout_us = 100,
        .fc_timeout_us = 100, .cf_timeout_us = 100
    };
    vhrc_can_callbacks callbacks = {&fxt, send_transport, deliver, event};
    CHECK(vhrc_can_transport_init(&fxt.transport, &config, &callbacks, 0) == VHRC_CAN_OK);
    uint8_t pdu[63];
    for (unsigned i = 0; i < sizeof pdu; ++i) pdu[i] = (uint8_t)i;
    CHECK(vhrc_can_transport_submit(&fxt.transport, pdu, sizeof pdu, 0) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&fxt.transport, 1) == VHRC_CAN_OK);
    uint64_t ff_token = fxt.adapter.pending_token;
    CHECK(mock.tx.field.dlc == DLC_64 && mock.tx_bytes[0] == 0x10 && mock.tx_bytes[1] == 63);
    CHECK(fxt.tx_results == 0);
    vhrc_can_frame fc = {.id = 0x101, .flags = VHRC_CAN_FD | VHRC_CAN_BRS, .len = 3,
                         .data = {0x30, 0, 0}};
    CHECK(forward_receive(&fxt, &fc, 2) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&fxt.transport, 3) == VHRC_CAN_BUSY);
    CHECK(mock.sends == 1 && fxt.tx_results == 0);
    CHECK(forward_completion(&fxt, ff_token, 1, 4) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&fxt.transport, 5) == VHRC_CAN_OK);
    uint64_t cf_token = fxt.adapter.pending_token;
    CHECK(cf_token > ff_token && mock.tx_bytes[0] == 0x21 && mock.tx_bytes[1] == pdu[62]);
    CHECK(forward_completion(&fxt, ff_token, 1, 6) == 0 && fxt.adapter.pending);
    CHECK(forward_completion(&fxt, cf_token, 1, 6) == VHRC_CAN_OK);
    CHECK(fxt.tx_results == 1 && fxt.last_tx == VHRC_CAN_OK);

    vhrc_can_frame ff = {.id = 0x101, .flags = VHRC_CAN_FD, .len = 64, .data = {0x10, 63}};
    memcpy(ff.data + 2, pdu, 62);
    CHECK(forward_receive(&fxt, &ff, 7) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&fxt.transport, 8) == VHRC_CAN_OK);
    uint64_t fc_token = fxt.adapter.pending_token;
    CHECK(mock.tx_bytes[0] == 0x30 && fxt.deliveries == 0);
    vhrc_can_frame cf = {.id = 0x101, .flags = VHRC_CAN_FD, .len = 2, .data = {0x21, 62}};
    CHECK(forward_receive(&fxt, &cf, 9) == VHRC_CAN_OK);
    memset(mock.rx_bytes, 0xa5, sizeof mock.rx_bytes);
    CHECK(fxt.deliveries == 1 && fxt.length == 63 && memcmp(fxt.pdu, pdu, 63) == 0);
    CHECK(forward_completion(&fxt, fc_token, 1, 10) == VHRC_CAN_OK);
    CHECK(fxt.tx_results == 1);

    CHECK(vhrc_can_transport_submit(&fxt.transport, pdu, 1, 11) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&fxt.transport, 12) == VHRC_CAN_OK);
    uint64_t old = fxt.adapter.pending_token;
    /* Mock owner quiesces/drains here; reset is NOT a hardware cancel action. */
    CHECK(vhrc_mcc_can_reset_after_quiesce(&fxt.adapter) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_reset(&fxt.transport, 13) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_submit(&fxt.transport, pdu, 1, 14) == VHRC_CAN_OK);
    CHECK(vhrc_can_transport_poll(&fxt.transport, 15) == VHRC_CAN_OK);
    CHECK(fxt.adapter.pending_token > old);
    CHECK(forward_completion(&fxt, old, 1, 16) == 0);
    CHECK(forward_completion(&fxt, fxt.adapter.pending_token, 0, 16) == VHRC_CAN_ERR_DRIVER);
    CHECK(fxt.last_tx == VHRC_CAN_ERR_DRIVER && fxt.link_errors == 1 && fxt.adapter.faulted);
    CHECK(mock.forbidden_calls == 0);
}

int main(void)
{
    vhrc_mcc_can a;
    memset(&a, 0, sizeof a);
    CHECK(vhrc_mcc_can_health(&a) == VHRC_CAN_ERR_ARGUMENT);
    CHECK(vhrc_mcc_can_init(NULL, &interface, 0) == VHRC_CAN_ERR_ARGUMENT);
    struct CAN_INTERFACE missing = interface;
    missing.Receive = NULL;
    CHECK(vhrc_mcc_can_init(&a, &missing, 0) == VHRC_CAN_ERR_ARGUMENT);
    test_mapping_and_copy();
    test_rejection_and_faults();
    test_transport_boundary();
    printf("{\"scope\":\"HOST_REAL_MCC_HEADER_MOCK\",\"checks\":%u,"
           "\"host_adapter_bytes\":%zu,\"target_execution\":false}\n", checks, sizeof a);
    return EXIT_SUCCESS;
}

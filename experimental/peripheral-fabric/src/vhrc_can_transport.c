#include "vhrc_can_transport.h"

#include <string.h>

/* ISO-TP PCI values are protocol constants, not a private fragment format. */
enum { TX_IDLE, TX_SF, TX_FF, TX_FC_WAIT, TX_CF, TX_FINAL };
enum { RX_IDLE, RX_CF };
enum { FRAME_NONE, FRAME_SF, FRAME_FF, FRAME_CF, FRAME_FC };

int vhrc_can_fd_dlc_to_length(unsigned dlc)
{
    static const uint8_t lengths[16] =
        {0,1,2,3,4,5,6,7,8,12,16,20,24,32,48,64};
    return dlc < 16u ? lengths[dlc] : -1;
}

int vhrc_can_fd_length_to_dlc(unsigned length)
{
    for (unsigned d = 0; d < 16u; ++d)
        if ((unsigned)vhrc_can_fd_dlc_to_length(d) == length) return (int)d;
    return -1;
}

static uint8_t wire_length(unsigned needed)
{
    for (unsigned d = 0; d < 16u; ++d) {
        unsigned n = (unsigned)vhrc_can_fd_dlc_to_length(d);
        if (n >= needed) return (uint8_t)n;
    }
    return 0;
}

static int stmin_valid(uint8_t value)
{
    return value <= 0x7fu || (value >= 0xf1u && value <= 0xf9u);
}

static uint32_t stmin_us(uint8_t value)
{
    if (value <= 0x7fu) return (uint32_t)value * 1000u;
    if (value >= 0xf1u && value <= 0xf9u)
        return (uint32_t)(value - 0xf0u) * 100u;
    /* Conservative ISO-TP interpretation of a reserved peer STmin, also used
     * by the Linux implementation: never transmit earlier than 127 ms. */
    return 127000u;
}

static void event(vhrc_can_transport *t, enum vhrc_can_event kind, int status)
{
    if (t->callbacks.on_event)
        t->callbacks.on_event(t->callbacks.context, kind, status);
}

static void clear_tx(vhrc_can_transport *t)
{
    t->tx_state = TX_IDLE;
    t->tx_length = t->tx_offset = 0;
    t->tx_timer_running = 0;
}

static void clear_rx(vhrc_can_transport *t)
{
    t->rx_state = RX_IDLE;
    t->rx_length = t->rx_offset = 0;
    t->rx_granted = t->rx_seen_cf = 0;
    t->fc_pending = 0;
}

static int tx_finish(vhrc_can_transport *t, int status)
{
    int active = t->tx_state != TX_IDLE;
    clear_tx(t);
    if (active) event(t, VHRC_CAN_TX_RESULT, status);
    return status;
}

static int rx_fail(vhrc_can_transport *t, int status)
{
    clear_rx(t);
    event(t, VHRC_CAN_RX_ERROR, status);
    return status;
}

static int fault(vhrc_can_transport *t, int status)
{
    int tx_active = t->tx_state != TX_IDLE;
    int rx_active = t->rx_state != RX_IDLE;
    t->faulted = 1;
    clear_tx(t);
    clear_rx(t);
    /* Keep a pending driver's token reserved until reset. The platform must
     * drain/cancel work before reset; we cannot cancel a CAN controller here. */
    if (tx_active) event(t, VHRC_CAN_TX_RESULT, status);
    if (rx_active) event(t, VHRC_CAN_RX_ERROR, status);
    event(t, VHRC_CAN_LINK_ERROR, status);
    return status;
}

static int enter(vhrc_can_transport *t, uint64_t now)
{
    if (!t || !t->initialized) return VHRC_CAN_ERR_ARGUMENT;
    if (t->faulted) return VHRC_CAN_ERR_FAULT;
    if (now < t->now_us) return fault(t, VHRC_CAN_ERR_CLOCK);
    t->now_us = now;
    return VHRC_CAN_OK;
}

/* Time spent ready for a CF, excluding both the peer's FC wait and STmin.
 * Differences avoid timestamp addition overflow near UINT64_MAX. */
static int tx_ready_elapsed(const vhrc_can_transport *t, uint64_t *elapsed)
{
    *elapsed = t->now_us - t->tx_since;
    if (t->tx_state == TX_CF && t->tx_seen_cf) {
        uint64_t since_complete = t->now_us - t->tx_last_complete;
        if (since_complete < t->tx_stmin_us) return 0;
        since_complete -= t->tx_stmin_us;
        if (*elapsed > since_complete) *elapsed = since_complete;
    }
    return 1;
}

static int expire(vhrc_can_transport *t)
{
    int result = VHRC_CAN_OK;
    if (t->pending_accepted &&
        t->now_us - t->pending_since >= t->config.send_timeout_us)
        return fault(t, VHRC_CAN_ERR_TIMEOUT);
    if (t->tx_state == TX_FC_WAIT && t->tx_timer_running &&
        t->now_us - t->tx_since >= t->config.fc_timeout_us)
        result = tx_finish(t, VHRC_CAN_ERR_TIMEOUT);
    if (!t->pending_accepted &&
        (t->tx_state == TX_SF || t->tx_state == TX_FF || t->tx_state == TX_CF)) {
        uint64_t elapsed;
        if (tx_ready_elapsed(t, &elapsed) && elapsed >= t->config.send_timeout_us)
            result = tx_finish(t, VHRC_CAN_ERR_TIMEOUT);
    }
    if (t->fc_pending && t->now_us - t->fc_since >= t->config.send_timeout_us)
        result = rx_fail(t, VHRC_CAN_ERR_TIMEOUT);
    else if (t->rx_state == RX_CF && t->rx_granted &&
             /* Before our CTS completes, the driver's send timer applies.
              * An early CF proves the peer saw CTS, even if its completion
              * notification is delayed: then restart from that CF instead. */
             !(t->pending_accepted && t->pending_kind == FRAME_FC &&
               t->pending_epoch == t->rx_epoch && !t->rx_seen_cf) &&
             t->now_us - t->rx_since >= t->config.cf_timeout_us)
        result = rx_fail(t, VHRC_CAN_ERR_TIMEOUT);
    return result;
}

int vhrc_can_transport_init(vhrc_can_transport *t, const vhrc_can_config *c,
                            const vhrc_can_callbacks *callbacks, uint64_t now)
{
    if (!t || !c || !callbacks || !callbacks->send_frame || !callbacks->on_pdu)
        return VHRC_CAN_ERR_ARGUMENT;
    uint32_t max_id = c->extended ? 0x1fffffffu : 0x7ffu;
    if (c->extended > 1 || c->brs > 1 || c->check_padding > 1 ||
        c->tx_id > max_id || c->rx_id > max_id || c->tx_id == c->rx_id ||
        !c->max_pdu || c->max_pdu > VHRC_CAN_TRANSPORT_MAX_PDU ||
        !stmin_valid(c->rx_stmin) || !c->send_timeout_us || !c->fc_timeout_us ||
        c->cf_timeout_us <= stmin_us(c->rx_stmin))
        return VHRC_CAN_ERR_ARGUMENT;
    memset(t, 0, sizeof *t);
    t->config = *c;
    t->callbacks = *callbacks;
    t->initialized = 1;
    t->now_us = now;
    t->next_token = 1;
    return VHRC_CAN_OK;
}

int vhrc_can_transport_submit(vhrc_can_transport *t, const uint8_t *data,
                              size_t length, uint64_t now)
{
    int rc = enter(t, now);
    if (rc != VHRC_CAN_OK) return rc;
    if (!data || !length || length > t->config.max_pdu)
        return VHRC_CAN_ERR_LENGTH;
    if (t->tx_state != TX_IDLE ||
        (t->pending_accepted && t->pending_kind != FRAME_FC)) return VHRC_CAN_BUSY;
    memcpy(t->tx_data, data, length);
    t->tx_length = (uint16_t)length;
    t->tx_offset = 0;
    t->tx_sequence = 1;
    t->tx_block_count = t->tx_block_size = t->tx_wait_count = 0;
    t->tx_seen_cf = t->tx_timer_running = 0;
    t->tx_stmin_us = 0;
    t->tx_since = now;
    t->tx_state = length <= 62u ? TX_SF : TX_FF;
    return VHRC_CAN_OK;
}

static int padding_ok(const vhrc_can_transport *t, const vhrc_can_frame *f,
                      unsigned start)
{
    if (!t->config.check_padding) return 1;
    for (unsigned i = start; i < f->len; ++i)
        if (f->data[i] != t->config.pad_byte) return 0;
    return 1;
}

static void queue_fc(vhrc_can_transport *t, uint8_t status)
{
    t->fc_pending = 1;
    t->fc_status = status;
    t->fc_since = t->now_us;
    t->rx_granted = 0;
    t->rx_block_count = 0;
}

static int receive_fc(vhrc_can_transport *t, const vhrc_can_frame *f)
{
    if (t->tx_state != TX_FC_WAIT) return VHRC_CAN_IGNORED;
    if (f->len < 3 || !padding_ok(t, f, 3))
        return tx_finish(t, VHRC_CAN_ERR_FRAME);
    switch (f->data[0] & 0x0fu) {
    case 0: /* Continue To Send. Parameters may change at a block boundary. */
        t->tx_block_size = f->data[1];
        t->tx_block_count = 0;
        t->tx_stmin_us = stmin_us(f->data[2]);
        t->tx_state = TX_CF;
        t->tx_since = t->now_us;
        t->tx_timer_running = 0;
        return VHRC_CAN_OK;
    case 1: /* WAIT, bounded across this entire outgoing PDU. */
        if (t->tx_wait_count >= t->config.wait_frame_limit)
            return tx_finish(t, VHRC_CAN_ERR_WAIT);
        ++t->tx_wait_count;
        t->tx_since = t->now_us;
        t->tx_timer_running = 1;
        return VHRC_CAN_OK;
    case 2:
        return tx_finish(t, VHRC_CAN_ERR_OVERFLOW);
    default:
        return tx_finish(t, VHRC_CAN_ERR_FLOW);
    }
}

static int receive_sf(vhrc_can_transport *t, const vhrc_can_frame *f)
{
    if (t->rx_state != RX_IDLE) rx_fail(t, VHRC_CAN_ERR_INTERRUPTED);
    unsigned pci = 1, length = f->data[0] & 0x0fu;
    if (f->len > 8u) {
        if (length != 0u || f->len < 2u) return rx_fail(t, VHRC_CAN_ERR_FRAME);
        pci = 2;
        length = f->data[1];
    }
    if (!length || length > 62u || pci + length > f->len ||
        !padding_ok(t, f, pci + length)) return rx_fail(t, VHRC_CAN_ERR_FRAME);
    if (length > t->config.max_pdu) return rx_fail(t, VHRC_CAN_ERR_OVERFLOW);
    memcpy(t->rx_data, f->data + pci, length);
    clear_rx(t);
    t->callbacks.on_pdu(t->callbacks.context, t->rx_data, length);
    return VHRC_CAN_OK;
}

static int receive_ff(vhrc_can_transport *t, const vhrc_can_frame *f)
{
    if (t->rx_state != RX_IDLE) rx_fail(t, VHRC_CAN_ERR_INTERRUPTED);
    if (f->len != 64u) return rx_fail(t, VHRC_CAN_ERR_FRAME);
    uint32_t length = ((uint32_t)(f->data[0] & 0x0fu) << 8) | f->data[1];
    if (!length) {
        /* 32-bit FF length is outside this bounded profile. Recognize enough
         * of its standard PCI to return Overflow, without copying payload. */
        length = ((uint32_t)f->data[2] << 24) | ((uint32_t)f->data[3] << 16) |
                 ((uint32_t)f->data[4] << 8) | f->data[5];
        if (length <= 4095u) return rx_fail(t, VHRC_CAN_ERR_FRAME);
    }
    if (length <= 62u) return rx_fail(t, VHRC_CAN_ERR_FRAME);
    if (t->rx_epoch == UINT64_MAX) return fault(t, VHRC_CAN_ERR_OVERFLOW);
    ++t->rx_epoch;
    if (length > t->config.max_pdu) {
        rx_fail(t, VHRC_CAN_ERR_OVERFLOW);
        queue_fc(t, 2);
        return VHRC_CAN_ERR_OVERFLOW;
    }
    memcpy(t->rx_data, f->data + 2, 62);
    t->rx_length = (uint16_t)length;
    t->rx_offset = 62;
    t->rx_sequence = 1;
    t->rx_seen_cf = 0;
    t->rx_state = RX_CF;
    queue_fc(t, 0);
    return VHRC_CAN_OK;
}

static int receive_cf(vhrc_can_transport *t, const vhrc_can_frame *f)
{
    if (t->rx_state != RX_CF) return VHRC_CAN_IGNORED;
    if (!t->rx_granted) return rx_fail(t, VHRC_CAN_ERR_FLOW);
    if ((f->data[0] & 0x0fu) != t->rx_sequence)
        return rx_fail(t, VHRC_CAN_ERR_SEQUENCE);
    unsigned remaining = (unsigned)(t->rx_length - t->rx_offset);
    unsigned take = remaining > 63u ? 63u : remaining;
    if ((remaining > 63u && f->len != 64u) || f->len < take + 1u ||
        !padding_ok(t, f, take + 1u)) return rx_fail(t, VHRC_CAN_ERR_FRAME);
    memcpy(t->rx_data + t->rx_offset, f->data + 1, take);
    t->rx_offset = (uint16_t)(t->rx_offset + take);
    t->rx_sequence = (uint8_t)((t->rx_sequence + 1u) & 0x0fu);
    t->rx_since = t->rx_last_cf = t->now_us;
    t->rx_seen_cf = 1;
    if (t->rx_offset == t->rx_length) {
        unsigned complete_length = t->rx_length;
        clear_rx(t);
        t->callbacks.on_pdu(t->callbacks.context, t->rx_data, complete_length);
        return VHRC_CAN_OK;
    }
    if (t->config.rx_block_size &&
        ++t->rx_block_count >= t->config.rx_block_size) queue_fc(t, 0);
    return VHRC_CAN_OK;
}

int vhrc_can_transport_receive(vhrc_can_transport *t, const vhrc_can_frame *f,
                               uint64_t now)
{
    int rc = enter(t, now);
    if (rc != VHRC_CAN_OK) return rc;
    if (!f) return VHRC_CAN_ERR_ARGUMENT;
    (void)expire(t);
    if (t->faulted) return VHRC_CAN_ERR_FAULT;
    if (f->id != t->config.rx_id ||
        ((f->flags & VHRC_CAN_EXTENDED) != 0) != (t->config.extended != 0))
        return VHRC_CAN_IGNORED;
    if (!(f->flags & VHRC_CAN_FD) || (f->flags & ~15u) || !f->len ||
        vhrc_can_fd_length_to_dlc(f->len) < 0)
        return rx_fail(t, VHRC_CAN_ERR_FRAME);
    switch (f->data[0] >> 4) {
    case 0: return receive_sf(t, f);
    case 1: return receive_ff(t, f);
    case 2: return receive_cf(t, f);
    case 3: return receive_fc(t, f);
    default: return rx_fail(t, VHRC_CAN_ERR_FRAME);
    }
}

static void make_frame(vhrc_can_transport *t, vhrc_can_frame *f, uint8_t kind)
{
    memset(f, 0, sizeof *f);
    memset(f->data, t->config.pad_byte, sizeof f->data);
    f->id = t->config.tx_id;
    f->flags = (uint8_t)(VHRC_CAN_FD | (t->config.extended ? VHRC_CAN_EXTENDED : 0) |
                         (t->config.brs ? VHRC_CAN_BRS : 0));
    t->pending_bytes = 0;
    if (kind == FRAME_FC) {
        f->len = 3;
        f->data[0] = (uint8_t)(0x30u | t->fc_status);
        f->data[1] = t->config.rx_block_size;
        f->data[2] = t->config.rx_stmin;
    } else if (kind == FRAME_SF) {
        unsigned pci = t->tx_length <= 7u ? 1u : 2u;
        f->len = wire_length((unsigned)t->tx_length + pci);
        f->data[0] = pci == 1u ? (uint8_t)t->tx_length : 0;
        if (pci == 2u) f->data[1] = (uint8_t)t->tx_length;
        memcpy(f->data + pci, t->tx_data, t->tx_length);
        t->pending_bytes = t->tx_length;
    } else if (kind == FRAME_FF) {
        f->len = 64;
        f->data[0] = (uint8_t)(0x10u | (t->tx_length >> 8));
        f->data[1] = (uint8_t)t->tx_length;
        memcpy(f->data + 2, t->tx_data, 62);
        t->pending_bytes = 62;
    } else {
        unsigned take = (unsigned)(t->tx_length - t->tx_offset);
        if (take > 63u) take = 63;
        f->len = wire_length(take + 1u);
        f->data[0] = (uint8_t)(0x20u | t->tx_sequence);
        memcpy(f->data + 1, t->tx_data + t->tx_offset, take);
        t->pending_bytes = (uint16_t)take;
    }
}

int vhrc_can_transport_poll(vhrc_can_transport *t, uint64_t now)
{
    int rc = enter(t, now);
    if (rc != VHRC_CAN_OK) return rc;
    rc = expire(t);
    if (rc != VHRC_CAN_OK) return rc;
    if (t->pending_accepted) return VHRC_CAN_BUSY;
    uint8_t kind = FRAME_NONE;
    if (t->fc_pending) kind = FRAME_FC; /* Flow control has bounded priority. */
    else if (t->tx_state == TX_SF) kind = FRAME_SF;
    else if (t->tx_state == TX_FF) kind = FRAME_FF;
    else if (t->tx_state == TX_CF) {
        uint64_t ignored;
        if (tx_ready_elapsed(t, &ignored)) kind = FRAME_CF;
    }
    if (kind == FRAME_NONE) return VHRC_CAN_OK;
    if (t->next_token == UINT64_MAX) return fault(t, VHRC_CAN_ERR_OVERFLOW);
    make_frame(t, &t->pending_frame, kind);
    uint64_t token = t->next_token;
    int accepted = t->callbacks.send_frame(t->callbacks.context, &t->pending_frame, token);
    if (accepted < 0) return fault(t, VHRC_CAN_ERR_DRIVER);
    if (!accepted) return VHRC_CAN_BUSY;
    ++t->next_token;
    t->pending_kind = kind;
    t->pending_token = token;
    t->pending_since = now;
    t->pending_accepted = 1;
    t->pending_epoch = t->rx_epoch;
    if (kind == FRAME_FC) {
        t->fc_pending = 0;
        if (!t->fc_status && t->rx_state == RX_CF) {
            t->rx_granted = 1;
            t->rx_seen_cf = 0;
            t->rx_since = now;
        }
    } else if (kind == FRAME_FF) {
        t->tx_offset = 62;
        t->tx_state = TX_FC_WAIT;
        t->tx_timer_running = 0;
    } else if (kind == FRAME_CF) {
        t->tx_offset = (uint16_t)(t->tx_offset + t->pending_bytes);
        t->tx_sequence = (uint8_t)((t->tx_sequence + 1u) & 0x0fu);
        if (t->tx_offset == t->tx_length) t->tx_state = TX_FINAL;
        else if (t->tx_block_size && ++t->tx_block_count >= t->tx_block_size) {
            t->tx_state = TX_FC_WAIT;
            t->tx_timer_running = 0;
        }
    }
    return VHRC_CAN_OK;
}

int vhrc_can_transport_tx_complete(vhrc_can_transport *t, uint64_t token,
                                   int success, uint64_t now)
{
    if (!t || !t->initialized) return VHRC_CAN_ERR_ARGUMENT;
    if (!t->pending_accepted || token != t->pending_token) return VHRC_CAN_IGNORED;
    int rc = enter(t, now);
    if (rc != VHRC_CAN_OK) return rc;
    if (now - t->pending_since >= t->config.send_timeout_us)
        return fault(t, VHRC_CAN_ERR_TIMEOUT);
    if (!success) return fault(t, VHRC_CAN_ERR_DRIVER);
    uint8_t kind = t->pending_kind;
    t->pending_kind = FRAME_NONE;
    t->pending_accepted = 0;
    if (kind == FRAME_FC) {
        if (t->pending_epoch == t->rx_epoch && t->rx_state == RX_CF &&
            t->rx_granted && !t->rx_seen_cf) t->rx_since = now;
        return VHRC_CAN_OK;
    }
    if (t->tx_state == TX_IDLE) return VHRC_CAN_OK; /* Already failed by FC. */
    if (kind == FRAME_SF || t->tx_state == TX_FINAL)
        return tx_finish(t, VHRC_CAN_OK);
    if (kind == FRAME_CF) {
        t->tx_last_complete = now;
        t->tx_seen_cf = 1;
    }
    if (t->tx_state == TX_FC_WAIT && !t->tx_timer_running) {
        t->tx_since = now;
        t->tx_timer_running = 1;
    } else if (t->tx_state == TX_CF) t->tx_since = now;
    return VHRC_CAN_OK;
}

int vhrc_can_transport_reset(vhrc_can_transport *t, uint64_t now)
{
    if (!t || !t->initialized) return VHRC_CAN_ERR_ARGUMENT;
    int tx_active = t->tx_state != TX_IDLE;
    int rx_active = t->rx_state != RX_IDLE;
    clear_tx(t);
    clear_rx(t);
    t->pending_accepted = t->pending_kind = 0;
    t->pending_token = 0;
    t->faulted = 0;
    t->now_us = now; /* A platform clock epoch may change during a reset. */
    if (tx_active) event(t, VHRC_CAN_TX_RESULT, VHRC_CAN_ERR_RESET);
    if (rx_active) event(t, VHRC_CAN_RX_ERROR, VHRC_CAN_ERR_RESET);
    return VHRC_CAN_OK;
}

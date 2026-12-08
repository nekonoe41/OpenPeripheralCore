#include "port_can_fd.h"
#include <limits.h>
#include <string.h>

const uint8_t RCP_MAC_BROADCAST[6] = {255, 255, 255, 255, 255, 255};

static int fail(rcp_port_t *p, int status)
{
    if (p && !p->fault) { p->fault = status; p->fault_count++; }
    return status;
}

static int update_time(rcp_port_t *p, uint64_t now)
{
    if (!p || !p->initialized) return VHRC_CAN_ERR_ARGUMENT;
    if (now < p->now_us || now > UINT64_MAX / 1000u) return fail(p, VHRC_CAN_ERR_CLOCK);
    p->now_us = now;
    return p->fault ? p->fault : VHRC_CAN_OK;
}

static int send_can(void *context, const vhrc_can_frame *frame, uint64_t token)
{
    rcp_port_t *p = context;
    if (p->fault) return -1;
    return p->config.send_frame(p->config.driver_context, frame, token);
}

static void received(void *context, const uint8_t *bytes, size_t length)
{
    rcp_port_t *p = context;
    if (p->fault) return;
    if (length > VHRC_CAN_TRANSPORT_MAX_PDU || p->rx_count == p->config.rx_capacity) {
        (void)fail(p, VHRC_CAN_ERR_OVERFLOW);
        return;
    }
    size_t tail = (p->rx_head + p->rx_count) % p->config.rx_capacity;
    vhrc_rcp_can_packet *slot = &p->config.rx_slots[tail];
    memcpy(slot->bytes, bytes, length);
    slot->length = (uint16_t)length;
    p->rx_count++;
    p->received_pdus++;
}

static void event(void *context, enum vhrc_can_event kind, int status)
{
    rcp_port_t *p = context;
    if (kind == VHRC_CAN_TX_RESULT) {
        p->tx_active = 0;
        if (status == VHRC_CAN_OK) p->completed_pdus++;
    }
    if (status < 0 && !p->resetting) (void)fail(p, status);
}

static int address_valid(const uint8_t address[6])
{
    static const uint8_t zero[6] = {0};
    return !(address[0] & 1u) && memcmp(address, zero, sizeof zero) != 0;
}

int vhrc_rcp_can_port_init(rcp_port_t *p, const vhrc_rcp_can_config *c, uint64_t now)
{
    if (!p || !c || !c->send_frame || !c->tx_slots || !c->rx_slots ||
        !c->tx_capacity || !c->rx_capacity || c->tx_capacity > 256u || c->rx_capacity > 256u ||
        !address_valid(c->local_address) || !address_valid(c->peer_address) ||
        memcmp(c->local_address, c->peer_address, 6) == 0 ||
        c->discovery_to_peer > 1 || now > UINT64_MAX / 1000u) return VHRC_CAN_ERR_ARGUMENT;
    memset(p, 0, sizeof *p);
    p->config = *c;
    p->now_us = now;
    vhrc_can_callbacks cb = {p, send_can, received, event};
    int result = vhrc_can_transport_init(&p->transport, &c->transport, &cb, now);
    if (result != VHRC_CAN_OK) return result;
    p->initialized = 1;
    return VHRC_CAN_OK;
}

int rcp_port_send_to(rcp_port_t *p, const uint8_t destination[6],
                     const uint8_t *bytes, uint16_t length)
{
    if (!p || !p->initialized || !destination || !bytes || !length) return VHRC_CAN_ERR_ARGUMENT;
    if (p->fault) return p->fault;
    if (length > p->config.transport.max_pdu) return fail(p, VHRC_CAN_ERR_LENGTH);
    if (memcmp(destination, p->config.peer_address, 6) != 0 &&
        !(p->config.discovery_to_peer && memcmp(destination, RCP_MAC_BROADCAST, 6) == 0))
        return fail(p, VHRC_CAN_ERR_ARGUMENT);
    if (p->tx_count == p->config.tx_capacity) return fail(p, VHRC_CAN_ERR_OVERFLOW);
    size_t tail = (p->tx_head + p->tx_count) % p->config.tx_capacity;
    vhrc_rcp_can_packet *slot = &p->config.tx_slots[tail];
    memcpy(slot->bytes, bytes, length);
    slot->length = length;
    p->tx_count++;
    p->accepted_pdus++;
    return length;
}

int rcp_port_send(rcp_port_t *p, const uint8_t *bytes, uint16_t length)
{
    if (!p) return VHRC_CAN_ERR_ARGUMENT;
    return rcp_port_send_to(p, p->config.peer_address, bytes, length);
}

uint64_t rcp_port_now_ns(rcp_port_t *p)
{
    return p && p->initialized ? p->now_us * 1000u : 0;
}

int vhrc_rcp_can_port_poll(rcp_port_t *p, uint64_t now)
{
    int status = update_time(p, now);
    if (status != VHRC_CAN_OK) return status;
    if (!p->tx_active && p->tx_count) {
        vhrc_rcp_can_packet *slot = &p->config.tx_slots[p->tx_head];
        status = vhrc_can_transport_submit(&p->transport, slot->bytes, slot->length, now);
        if (status != VHRC_CAN_OK) return fail(p, status < 0 ? status : VHRC_CAN_ERR_FAULT);
        p->tx_active = 1;
        p->tx_head = (p->tx_head + 1u) % p->config.tx_capacity;
        p->tx_count--;
    }
    status = vhrc_can_transport_poll(&p->transport, now);
    return p->fault ? p->fault : status;
}

int vhrc_rcp_can_port_receive(rcp_port_t *p, const vhrc_can_frame *frame, uint64_t now)
{
    int status = update_time(p, now);
    if (status != VHRC_CAN_OK) return status;
    status = vhrc_can_transport_receive(&p->transport, frame, now);
    if (status < 0 && !p->fault) return fail(p, status);
    return p->fault ? p->fault : status;
}

int vhrc_rcp_can_port_tx_complete(rcp_port_t *p, uint64_t token, int success, uint64_t now)
{
    /* A driver completion can still arrive after a latched port error. */
    if (!p || !p->initialized || now < p->now_us || now > UINT64_MAX / 1000u)
        return fail(p, VHRC_CAN_ERR_CLOCK);
    p->now_us = now;
    int status = vhrc_can_transport_tx_complete(&p->transport, token, success, now);
    if (status < 0 && !p->fault) return fail(p, status);
    return p->fault ? p->fault : status;
}

int vhrc_rcp_can_port_read(rcp_port_t *p, uint8_t *bytes, size_t capacity)
{
    if (!p || !p->initialized || !bytes) return VHRC_CAN_ERR_ARGUMENT;
    if (p->fault) return p->fault;
    if (!p->rx_count) return 0;
    vhrc_rcp_can_packet *slot = &p->config.rx_slots[p->rx_head];
    if (capacity < slot->length) return VHRC_CAN_ERR_LENGTH;
    memcpy(bytes, slot->bytes, slot->length);
    int length = slot->length;
    p->rx_head = (p->rx_head + 1u) % p->config.rx_capacity;
    p->rx_count--;
    return length;
}

int vhrc_rcp_can_port_reset(rcp_port_t *p, uint64_t now)
{
    if (!p || !p->initialized || now < p->now_us || now > UINT64_MAX / 1000u)
        return VHRC_CAN_ERR_ARGUMENT;
    p->resetting = 1;
    int status = vhrc_can_transport_reset(&p->transport, now);
    p->resetting = 0;
    if (status != VHRC_CAN_OK) return fail(p, status);
    p->now_us = now;
    p->tx_head = p->tx_count = p->rx_head = p->rx_count = 0;
    p->tx_active = 0;
    p->fault = 0;
    return VHRC_CAN_OK;
}

/* Test-only whole-PDU FIFO. No transport codec, fragmentation or CAN state.
 * Compiled instead of port_can_fd.c for the independent delivery baseline. */
#include "port_can_fd.h"
#include <assert.h>
#include <string.h>

const uint8_t RCP_MAC_BROADCAST[6] = {255,255,255,255,255,255};

int rcp_port_send_to(rcp_port_t *p, const uint8_t dst[6], const uint8_t *data, uint16_t n)
{
    assert(p && data && n && n <= VHRC_CAN_TRANSPORT_MAX_PDU);
    assert(memcmp(dst, p->config.peer_address, 6) == 0 ||
           (p->config.discovery_to_peer && memcmp(dst, RCP_MAC_BROADCAST, 6) == 0));
    assert(p->tx_count < p->config.tx_capacity);
    size_t index = (p->tx_head + p->tx_count) % p->config.tx_capacity;
    p->config.tx_slots[index].length = n;
    memcpy(p->config.tx_slots[index].bytes, data, n);
    p->tx_count++;
    p->accepted_pdus++;
    return n;
}
int rcp_port_send(rcp_port_t *p, const uint8_t *data, uint16_t n)
{ return rcp_port_send_to(p, p->config.peer_address, data, n); }
uint64_t rcp_port_now_ns(rcp_port_t *p) { return p->now_us * 1000u; }

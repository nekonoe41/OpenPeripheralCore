#ifndef VHRC_RCP_PORT_CAN_FD_H
#define VHRC_RCP_PORT_CAN_FD_H

/* Select this backend instead of the upstream UDP/Ethernet port, never with it.
 * RCP/AVTPDU bytes remain unchanged. One configured physical ISO-TP peer.
 * All calls, core dispatch and CAN callbacks must share one serialized owner.
 */
#include "core/port.h"
#include "vhrc_can_transport.h"
#include <stddef.h>

typedef struct {
    uint16_t length;
    uint8_t bytes[VHRC_CAN_TRANSPORT_MAX_PDU];
} vhrc_rcp_can_packet;

typedef struct {
    vhrc_can_config transport;
    uint8_t local_address[6], peer_address[6]; /* Logical RCP addresses, not CAN MACs. */
    uint8_t discovery_to_peer; /* Map all-FF discovery to this known peer only. */
    vhrc_rcp_can_packet *tx_slots, *rx_slots;
    size_t tx_capacity, rx_capacity;
    void *driver_context;
    int (*send_frame)(void *, const vhrc_can_frame *, uint64_t token);
} vhrc_rcp_can_config;

struct rcp_port {
    vhrc_can_transport transport;
    vhrc_rcp_can_config config;
    uint64_t now_us;
    size_t tx_head, tx_count, rx_head, rx_count;
    uint32_t accepted_pdus, completed_pdus, received_pdus, fault_count;
    int fault;
    uint8_t initialized, tx_active, resetting;
};

/* Slot arrays, config and port must not overlap. Storage is supplied by owner;
 * no allocation. Packet capacity is a deployment choice and included in RAM.
 * send_to success means copied into bounded queue, not wire completion.
 * Upstream core ignores some send errors: ANY queue/route/link fault latches.
 * Owner MUST stop dispatch, report UNKNOWN outcomes and quiesce the driver on
 * fault. Actions already executed cannot be rolled back by this port.
 */
int vhrc_rcp_can_port_init(rcp_port_t *, const vhrc_rcp_can_config *, uint64_t now_us);
int vhrc_rcp_can_port_poll(rcp_port_t *, uint64_t now_us);
int vhrc_rcp_can_port_receive(rcp_port_t *, const vhrc_can_frame *, uint64_t now_us);
int vhrc_rcp_can_port_tx_complete(rcp_port_t *, uint64_t token, int success, uint64_t now_us);

/* Return complete PDU length, zero when empty, negative on error. Too-small
 * buffers do not consume a packet. Caller uses config.peer_address as source
 * for rcs_on_frame_from(... RCP_ETHERTYPE_1722 ...). No Ethernet frame or
 * hardware timestamp is manufactured. gPTP/time synchronization is separate.
 */
int vhrc_rcp_can_port_read(rcp_port_t *, uint8_t *, size_t capacity);

/* Only after stopping/cancelling/draining driver work and resetting the RCP
 * session state. Drops pending PDU queues; no automatic application retry.
 */
int vhrc_rcp_can_port_reset(rcp_port_t *, uint64_t now_us);

#endif

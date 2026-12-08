#ifndef VHRC_SERVER_CAN_FD_H
#define VHRC_SERVER_CAN_FD_H
#include "port_can_fd.h"
#include "rc_server/rcs_core.h"

/* Bind an initialized CAN port to the unchanged TC18 server. The caller owns
 * static storage, its environment/backend and the quiesced driver lifecycle.
 * RC1 needs the upstream register-map capacity; no endpoint is added here. */
int vhrc_rcp_can_server_init(rcs_t *server, rcp_port_t *port,
                           const rcs_env_t *environment, int profile);

/* Serialized owner-loop operation: update the clock, service at most one
 * complete PDU, run the unchanged server timers, then progress its TX queue.
 * Never begin another core call after a latched port fault. An already entered
 * upstream call is not preempted. A negative return requires the
 * owner's application fault policy; executed side effects cannot be undone.
 * Uses a 1500-byte local PDU buffer plus the upstream call stack. The bounded
 * PDU count is not a proof of execution time. Do not call from a CAN ISR. */
int vhrc_rcp_can_server_step(rcs_t *server, rcp_port_t *port, uint64_t now_us);
#endif

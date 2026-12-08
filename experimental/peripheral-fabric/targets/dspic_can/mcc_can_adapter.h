#ifndef VHRC_MCC_CAN_ADAPTER_H
#define VHRC_MCC_CAN_ADAPTER_H

/* Include the actual board-generated MCC header via its include path. No copy
 * of Microchip headers or register definitions is distributed here. Verified
 * Host source compatibility: CK256MP508 CAN driver 1.1.1, pinned in README.md.
 * An AK generated interface requires its own compatibility/target checks. */
#include "can_interface.h"
#include "vhrc_can_transport.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    const struct CAN_INTERFACE *driver;
    uint64_t pending_token;
    unsigned tx_fifo;
    uint8_t initialized, pending, faulted;
} vhrc_mcc_can;

/* Fresh, quiescent storage only. The board owns CAN initialization, valid FIFO
 * selection, FD payload=64/BRS configuration, timing, transceiver and filters.
 * driver and its function pointers remain valid/immutable until shutdown.
 * All calls share the transport's serialized owner; ISR handlers only latch
 * events. No callback may reenter this adapter. Buffer/object ranges must not
 * overlap. A native Receive may reuse its data pointer on the next call.
 * These functions never call Initialize, OperationModeSet, Tasks or an SFR. */
int vhrc_mcc_can_init(vhrc_mcc_can *, const struct CAN_INTERFACE *, unsigned tx_fifo);

/* Direct vhrc_can_callbacks.send_frame / RCP driver callback. Returns 1 only
 * after native FIFO acceptance, 0 for busy, negative for a latched error.
 * Only one native frame may be outstanding. ESI cannot be requested through
 * this MCC API. Frame data is copied synchronously by the pinned Transmit. */
int vhrc_mcc_can_send_frame(void *, const vhrc_can_frame *, uint64_t token);

/* At most one native Receive; copy its borrowed bytes before returning.
 * 1 = complete FD data frame in out, 0 = no frame, negative = latched error.
 * out is unchanged unless a frame is returned. Forward through the owning
 * vhrc_rcp_can_port_receive (or raw transport_receive) using owner's now_us.
 * Native fields expose neither ESI nor a CAN capture timestamp. FD/BRS/ID/DLC
 * are preserved; absence of ESI in out is unavailable metadata, not evidence
 * that the transmitter was error-active. Hardware RX filters are board-owned. */
int vhrc_mcc_can_receive_one(vhrc_mcc_can *, vhrc_can_frame *out);

/* Consume a board-confirmed TX outcome, never inferred from FIFO availability.
 * The board must identify the one pending token from a real TX completion or
 * terminal error source. Returns 1 once for a matching token, 0 for stale or
 * duplicate notifications, negative for invalid arguments. On return 1,
 * forward token and *effective_success to the owning port/transport
 * tx_complete(..., now_us), exactly once. Bus-off/latched errors force failure.
 * A successful result is local CAN completion, not peer RCP execution.
 * No completion is manufactured by send_frame or receive_one. */
int vhrc_mcc_can_take_completion(vhrc_mcc_can *, uint64_t token,
                                int board_success, int *effective_success);

/* Check bus-off even when no RX/TX is queued. Any negative result requires the
 * owner to stop dispatch and report unknown application outcomes. */
int vhrc_mcc_can_health(vhrc_mcc_can *);

/* Owner forwards latched RX overflow, controller/system error or exhausted TX
 * attempts here BEFORE receive. The pinned Receive clears RX overflow flags
 * without returning loss status; the board must observe/latch that event.
 * This marks local state only: it cannot cancel controller work or IRQs. */
int vhrc_mcc_can_report_fault(vhrc_mcc_can *);

/* Only after board stops/cancels/drains old TX, discards queued RX and stale
 * IRQ events, and is no longer bus-off. Then reset the owning RCP/transport
 * session separately. No controller configuration or recovery is performed. */
int vhrc_mcc_can_reset_after_quiesce(vhrc_mcc_can *);

#ifdef __cplusplus
}
#endif
#endif

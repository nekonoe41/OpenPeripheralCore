#include "mcc_can_adapter.h"

#include <string.h>

int vhrc_mcc_can_init(vhrc_mcc_can *a, const struct CAN_INTERFACE *d,
                       unsigned tx_fifo)
{
    if (!a || !d || !d->IsBusOff || !d->Transmit ||
        !d->TransmitFIFOStatusGet || !d->Receive) return VHRC_CAN_ERR_ARGUMENT;
    memset(a, 0, sizeof *a);
    a->driver = d;
    a->tx_fifo = tx_fifo;
    a->initialized = 1;
    return vhrc_mcc_can_health(a);
}

int vhrc_mcc_can_report_fault(vhrc_mcc_can *a)
{
    if (!a || !a->initialized) return VHRC_CAN_ERR_ARGUMENT;
    a->faulted = 1;
    return VHRC_CAN_ERR_DRIVER;
}

int vhrc_mcc_can_health(vhrc_mcc_can *a)
{
    if (!a || !a->initialized) return VHRC_CAN_ERR_ARGUMENT;
    if (a->faulted || a->driver->IsBusOff())
        return vhrc_mcc_can_report_fault(a);
    return VHRC_CAN_OK;
}

int vhrc_mcc_can_send_frame(void *context, const vhrc_can_frame *f,
                           uint64_t token)
{
    vhrc_mcc_can *a = context;
    int rc = vhrc_mcc_can_health(a);
    if (rc < 0) return rc;
    if (!f || !token) return vhrc_mcc_can_report_fault(a);
    int dlc = vhrc_can_fd_length_to_dlc(f->len);
    if (!(f->flags & VHRC_CAN_FD) || (f->flags & ~7u) || dlc < 0 ||
        f->id > ((f->flags & VHRC_CAN_EXTENDED) ? 0x1fffffffu : 0x7ffu))
        return vhrc_mcc_can_report_fault(a);
    if (a->pending) return 0;
    enum CAN_TX_FIFO_STATUS fifo = a->driver->TransmitFIFOStatusGet(a->tx_fifo);
    if (fifo == CAN_TX_FIFO_FULL) return 0;
    if (fifo != CAN_TX_FIFO_AVAILABLE) return vhrc_mcc_can_report_fault(a);
    uint8_t payload[64];
    struct CAN_MSG_OBJ msg;
    memset(&msg, 0, sizeof msg);
    memcpy(payload, f->data, f->len);
    msg.msgId = f->id;
    msg.field.idType = (f->flags & VHRC_CAN_EXTENDED) ? CAN_FRAME_EXT : CAN_FRAME_STD;
    msg.field.frameType = CAN_FRAME_DATA;
    msg.field.formatType = CAN_FD_FORMAT;
    msg.field.brs = (f->flags & VHRC_CAN_BRS) ? CAN_BRS_MODE : CAN_NON_BRS_MODE;
    msg.field.dlc = (unsigned)dlc;
    msg.data = payload;
    /* Status 3 also equals DLC_ERROR | BRS_ERROR in this driver. Only the
     * preceding FIFO status is treated as busy; any Transmit error is fatal. */
    if (a->driver->Transmit(a->tx_fifo, &msg) != CAN_TX_MSG_REQUEST_SUCCESS)
        return vhrc_mcc_can_report_fault(a);
    a->pending_token = token;
    a->pending = 1;
    return 1;
}

int vhrc_mcc_can_receive_one(vhrc_mcc_can *a, vhrc_can_frame *out)
{
    if (!out) return VHRC_CAN_ERR_ARGUMENT;
    int rc = vhrc_mcc_can_health(a);
    if (rc < 0) return rc;
    struct CAN_MSG_OBJ msg;
    memset(&msg, 0, sizeof msg);
    if (!a->driver->Receive(&msg)) return 0;
    int length = vhrc_can_fd_dlc_to_length(msg.field.dlc);
    if (msg.field.frameType != CAN_FRAME_DATA ||
        msg.field.formatType != CAN_FD_FORMAT || length < 0 ||
        (length && !msg.data) ||
        msg.msgId > (msg.field.idType == CAN_FRAME_EXT ? 0x1fffffffu : 0x7ffu))
        return vhrc_mcc_can_report_fault(a);
    vhrc_can_frame frame;
    memset(&frame, 0, sizeof frame);
    frame.id = msg.msgId;
    frame.flags = (uint8_t)(VHRC_CAN_FD |
        (msg.field.idType == CAN_FRAME_EXT ? VHRC_CAN_EXTENDED : 0) |
        (msg.field.brs == CAN_BRS_MODE ? VHRC_CAN_BRS : 0));
    frame.len = (uint8_t)length;
    if (length) memcpy(frame.data, msg.data, (size_t)length);
    *out = frame;
    return 1;
}

int vhrc_mcc_can_take_completion(vhrc_mcc_can *a, uint64_t token,
                                int board_success, int *effective_success)
{
    if (!a || !a->initialized || !effective_success ||
        (board_success != 0 && board_success != 1)) return VHRC_CAN_ERR_ARGUMENT;
    if (!a->pending || token != a->pending_token) return 0;
    *effective_success = board_success && vhrc_mcc_can_health(a) == VHRC_CAN_OK;
    a->pending = 0;
    a->pending_token = 0;
    if (!*effective_success) (void)vhrc_mcc_can_report_fault(a);
    return 1;
}

int vhrc_mcc_can_reset_after_quiesce(vhrc_mcc_can *a)
{
    if (!a || !a->initialized) return VHRC_CAN_ERR_ARGUMENT;
    if (a->driver->IsBusOff()) return vhrc_mcc_can_report_fault(a);
    a->pending = 0;
    a->pending_token = 0;
    a->faulted = 0;
    return VHRC_CAN_OK;
}

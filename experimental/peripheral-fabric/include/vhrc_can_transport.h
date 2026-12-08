#ifndef VHRC_CAN_TRANSPORT_H
#define VHRC_CAN_TRANSPORT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Bounded normal/physical-addressing ISO-TP research implementation, CAN FD
 * TX_DL=64. No Ethernet, RCP, CAN peripheral endpoint, HAL or dynamic allocation.
 * This maximum preserves the pinned simulator's complete 1500-byte AVTPDU.
 * A different build may reduce it, but must reject larger PDUs explicitly. */
#ifndef VHRC_CAN_TRANSPORT_MAX_PDU
#define VHRC_CAN_TRANSPORT_MAX_PDU 1500u
#endif
#if VHRC_CAN_TRANSPORT_MAX_PDU < 63 || VHRC_CAN_TRANSPORT_MAX_PDU > 4095
#error "VHRC_CAN_TRANSPORT_MAX_PDU must be between 63 and 4095"
#endif

enum vhrc_can_status {
    VHRC_CAN_OK = 0,
    VHRC_CAN_BUSY = 1,
    VHRC_CAN_IGNORED = 2,
    VHRC_CAN_ERR_ARGUMENT = -1,
    VHRC_CAN_ERR_LENGTH = -2,
    VHRC_CAN_ERR_FRAME = -3,
    VHRC_CAN_ERR_SEQUENCE = -4,
    VHRC_CAN_ERR_TIMEOUT = -5,
    VHRC_CAN_ERR_OVERFLOW = -6,
    VHRC_CAN_ERR_WAIT = -7,
    VHRC_CAN_ERR_DRIVER = -8,
    VHRC_CAN_ERR_CLOCK = -9,
    VHRC_CAN_ERR_RESET = -10,
    VHRC_CAN_ERR_INTERRUPTED = -11,
    VHRC_CAN_ERR_FLOW = -12,
    VHRC_CAN_ERR_FAULT = -13
};

enum vhrc_can_frame_flags {
    VHRC_CAN_EXTENDED = 1u, /* 29-bit CAN identifier, otherwise 11-bit. */
    VHRC_CAN_FD = 2u,
    VHRC_CAN_BRS = 4u,
    VHRC_CAN_ESI = 8u
};

typedef struct {
    uint32_t id;           /* Identifier only: no SocketCAN flag bits. */
    uint8_t flags;
    uint8_t len;           /* Actual CAN data bytes, NOT a DLC code. */
    uint8_t data[64];
} vhrc_can_frame;

/* Exact conversions; invalid input returns -1. No implicit rounding. */
int vhrc_can_fd_dlc_to_length(unsigned dlc);
int vhrc_can_fd_length_to_dlc(unsigned length);

enum vhrc_can_event {
    VHRC_CAN_TX_RESULT = 1, /* OK = last frame's local driver completion. */
    VHRC_CAN_RX_ERROR = 2, /* No partial PDU is delivered. */
    VHRC_CAN_LINK_ERROR = 3
};

typedef struct {
    uint32_t tx_id, rx_id; /* One preconfigured peer; IDs must differ. */
    uint8_t extended;     /* Both configured IDs use the same width: 0 or 1. */
    uint8_t brs;          /* Transmit BRS: 0 or 1; receive accepts either. */
    uint16_t max_pdu;     /* 1..VHRC_CAN_TRANSPORT_MAX_PDU, both directions. */
    uint8_t rx_block_size;/* 0 = no further FC required after initial CTS. */
    uint8_t rx_stmin;     /* ISO-TP: 00..7f ms, f1..f9 = 100..900 us. */
    uint8_t wait_frame_limit; /* Bound accepted peer WAITs; zero rejects WAIT. */
    uint8_t pad_byte;     /* Transmit padding value. */
    uint8_t check_padding;/* 0 = ignore pad content; 1 = require pad_byte. */
    uint32_t send_timeout_us; /* Driver acceptance/completion bound, nonzero. */
    uint32_t fc_timeout_us;   /* Wait for peer FC, nonzero. */
    uint32_t cf_timeout_us;   /* Wait for peer CF; greater than rx STmin. */
} vhrc_can_config;

typedef struct {
    void *context;
    /* Called only by poll(). Must copy the complete frame before returning.
     * >0 accepted: deliver exactly one tx_complete(token, ...) notification.
     *  0 busy: no acceptance and no later completion for this attempt.
     * <0 failed: no acceptance; link latches a driver fault.
     * Never call transport functions synchronously from this callback. */
    int (*send_frame)(void *, const vhrc_can_frame *, uint64_t token);
    /* Complete PDU only. Buffer is borrowed for this callback; copy if retained.
     * submit() is permitted here, with the same current now_us; no other API
     * may be called recursively. A callback must not modify this buffer. */
    void (*on_pdu)(void *, const uint8_t *, size_t length);
    /* TX success is local frame completion, NOT peer application execution or
     * a positive RCP response. No automatic application-level retry occurs.
     * submit() is also permitted from this callback using current now_us. */
    void (*on_event)(void *, enum vhrc_can_event, int status);
} vhrc_can_callbacks;

/* Public storage so callers can allocate statically. Fields are implementation
 * state: do not edit/copy an initialized object or overlap it with config,
 * callback objects or driver storage. All calls and callbacks are serialized;
 * IRQ/thread races are outside this host-tested contract. */
typedef struct {
    vhrc_can_config config;
    vhrc_can_callbacks callbacks;
    uint8_t tx_data[VHRC_CAN_TRANSPORT_MAX_PDU];
    uint8_t rx_data[VHRC_CAN_TRANSPORT_MAX_PDU];
    vhrc_can_frame pending_frame;
    uint64_t now_us, next_token, pending_token;
    uint64_t pending_since, tx_since, tx_last_complete, fc_since;
    uint64_t rx_since, rx_last_cf, rx_epoch, pending_epoch;
    uint32_t tx_stmin_us;
    uint16_t tx_length, tx_offset, rx_length, rx_offset, pending_bytes;
    uint8_t initialized, faulted, tx_state, rx_state;
    uint8_t tx_sequence, tx_block_size, tx_block_count, tx_wait_count;
    uint8_t rx_sequence, rx_block_count, rx_seen_cf, rx_granted;
    uint8_t pending_kind, pending_accepted, fc_pending, fc_status;
    uint8_t tx_seen_cf, tx_timer_running;
} vhrc_can_transport;

/* init() is for fresh/quiescent storage. It does not cancel driver work. Both
 * callbacks send_frame/on_pdu are required; on_event may be NULL. */
int vhrc_can_transport_init(vhrc_can_transport *, const vhrc_can_config *,
                            const vhrc_can_callbacks *, uint64_t now_us);

/* Copies an entire nonempty PDU before returning OK; source may then be reused.
 * One TX at a time; BUSY never replaces an accepted PDU. Source must not overlap
 * tx_data (rx_data is allowed from on_pdu). Transmission begins in poll(). */
int vhrc_can_transport_submit(vhrc_can_transport *, const uint8_t *, size_t,
                              uint64_t now_us);
int vhrc_can_transport_receive(vhrc_can_transport *, const vhrc_can_frame *,
                               uint64_t now_us);
int vhrc_can_transport_poll(vhrc_can_transport *, uint64_t now_us);
int vhrc_can_transport_tx_complete(vhrc_can_transport *, uint64_t token,
                                   int success, uint64_t now_us);

/* Driver must first stop/cancel/drain old work and discard old queued frames.
 * reset drops partial RX/TX, emits error outcomes and clears a latched fault.
 * Tokens remain monotonic; old completions are ignored. CAN/ISO-TP has no epoch
 * on the wire: a late SF/new FF cannot be recognized as belonging to a prior
 * session. RCP must retain sequence/transaction/replay validation. */
int vhrc_can_transport_reset(vhrc_can_transport *, uint64_t now_us);

#ifdef __cplusplus
}
#endif
#endif

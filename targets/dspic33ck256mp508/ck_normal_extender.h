#ifndef CK_NORMAL_EXTENDER_H
#define CK_NORMAL_EXTENDER_H

#include "ck_board.h"
#include "pe_spi_transport.h"

/* Separate, exclusive-ownership image. It never calls the master platform.
 * This implementation supports Port-D RP64..RP79 for the five link signals;
 * The unresolved image keeps RP67/RD3. The explicit DM330030 evaluation image
 * uses RP69/RD5 to avoid the on-board MCP2221A UART transmitter on RD3.
 */
#if defined(CK_NORMAL_EXTENDER_DM330030)
#define CK_NE_GPIO_RP 69u
#define CK_NE_GPIO_MASK UINT16_C(0x0020)
#else
#define CK_NE_GPIO_RP 67u
#define CK_NE_GPIO_MASK CK_GPIO_STATUS_MASK
#endif

typedef struct {
    const char *authority; /* reviewed schematic/pin/voltage/load reference */
    bool routing_reviewed, timing_reviewed, resources_reviewed;
    /* Explicit bench-only timing assumption; does not claim measured WCET. */
    bool evaluation_timing;
    /* Bench-only host-chosen session handshake; no target flash writes. */
    bool host_session;
    uint8_t sck_rp, mosi_rp, miso_rp, ss_rp, ready_rp;
    uint32_t max_sck_hz, max_poll_us, min_ss_high_us, min_ss_setup_us;
    pe_profile_t profile;
    /* Must atomically reserve a fresh durable nonzero epoch, surviving reset
     * and power loss. A constant, volatile counter or timer is not sufficient.
     * Required unless host_session is true; the two modes are exclusive.
     * No default implementation is supplied and no flash is written here.
     */
    mcu_hal_status_t (*next_session)(uint32_t *session);
    /* Optional input provider, after clock/monotonic binding and before pe_init.
     * Required only with PE_CAP_TOUCH; must bind a real initialized provider.
     * On failure no SPI/READY is enabled. No callback may take SPI ownership.
     */
    mcu_hal_status_t (*initialize_touch)(mcu_hal_touch_t **touch);
} ck_normal_extender_board_t;

typedef struct {
    pe_t service;
    pe_spi_transport_t transport;
    ck_normal_extender_board_t board;
    uint16_t sck_mask, mosi_mask, miso_mask, ss_mask, ready_mask;
    bool platform_ready;
} ck_normal_extender_t;

/* One initialization per boot; not a live-reconfiguration API. Board object
 * is copied. A failing session/descriptor never enables SPI or READY.
 */
mcu_hal_status_t ck_normal_extender_initialize(
    ck_normal_extender_t *image, const ck_normal_extender_board_t *board);
void ck_normal_extender_poll(ck_normal_extender_t *image);

/* Generic build returns NULL. CK_NORMAL_EXTENDER_DM330030 selects the explicit
 * evaluation provider and must also compile ck_normal_extender_hal.c.
 * Replace that provider, not the driver, for a reviewed production board.
 */
const ck_normal_extender_board_t *ck_normal_extender_board(void);

#endif

#ifndef PE_SPI_TRANSPORT_H
#define PE_SPI_TRANSPORT_H

#include "port_extender.h"

/* Experimental image-internal polling transport, not a native HAL contract.
 * All callbacks run in the single owner task, never from an interrupt. The
 * target owns registers, pin routing, physical CS sampling and time deadlines.
 */
typedef struct {
    void *context;
    void (*set_ready)(void *context, bool ready); /* reviewed separate READY output */
    bool (*selected)(void *context); /* true while physical active-low SS is low */
    bool (*rx_ready)(void *context);
    uint8_t (*read_byte)(void *context);
    bool (*tx_ready)(void *context); /* space in TX data register/FIFO */
    void (*write_byte)(void *context, uint8_t byte);
    uint32_t (*faults)(void *context); /* nonzero latched overflow/transport error */
    /* Called only with SS high. Flush/reset RX/TX/errors, reapply reviewed SPI
     * client profile, enable reception. Bound synchronization by real time.
     * Host must not assert SS until the transport is ready/preloaded.
     */
    mcu_hal_status_t (*restart)(void *context);
    void (*stop)(void *context); /* disable SPI, cease driving MISO */
} pe_spi_hw_t;

typedef struct {
    pe_t *service;
    pe_spi_hw_t hw;
    uint8_t tx[PE_FRAME_SIZE], rx[PE_FRAME_SIZE];
    size_t tx_count, rx_count;
    bool initialized, ready, selected, invalid;
    mcu_hal_status_t status;
    uint32_t completed_frames, rejected_frames;
} pe_spi_transport_t;

mcu_hal_status_t pe_spi_transport_init(pe_spi_transport_t *transport,
                                      pe_t *service, const pe_spi_hw_t *hardware);
void pe_spi_transport_poll(pe_spi_transport_t *transport);
bool pe_spi_transport_ready(const pe_spi_transport_t *transport);
void pe_spi_transport_stop(pe_spi_transport_t *transport);

#endif

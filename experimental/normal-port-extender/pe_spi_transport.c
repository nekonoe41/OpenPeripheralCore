#include "pe_spi_transport.h"
#include <string.h>

static void ready(pe_spi_transport_t *t, bool value)
{
    t->ready = value;
    t->hw.set_ready(t->hw.context, value);
}

static void fill_tx(pe_spi_transport_t *t)
{
    /* At most one frame is queued, even if a broken adapter always says ready.
     * There are no spin-count timeouts and no unbounded peripheral waits here.
     */
    while (t->tx_count < PE_FRAME_SIZE && t->hw.tx_ready(t->hw.context)) {
        t->hw.write_byte(t->hw.context, t->tx[t->tx_count]);
        ++t->tx_count;
    }
}

static mcu_hal_status_t prepare(pe_spi_transport_t *t)
{
    ready(t, false);
    if (t->hw.selected(t->hw.context)) return MCU_HAL_EBUSY;
    t->status = t->hw.restart(t->hw.context);
    if (t->status != MCU_HAL_OK) {
        t->hw.stop(t->hw.context);
        return t->status;
    }
    t->rx_count = 0; t->tx_count = 0; t->invalid = false;
    pe_spi_snapshot_reply(t->service, t->tx);
    fill_tx(t);
    /* A board/host must hold SS high throughout restart/preload. If it did not,
     * discard the whole transaction; never process a partially captured frame.
     */
    if (!t->tx_count || t->hw.selected(t->hw.context) || t->hw.faults(t->hw.context)) {
        t->hw.stop(t->hw.context);
        t->status = MCU_HAL_EIO;
        return t->status;
    }
    ready(t, true);
    return MCU_HAL_OK;
}

mcu_hal_status_t pe_spi_transport_init(pe_spi_transport_t *t, pe_t *service,
                                      const pe_spi_hw_t *hardware)
{
    if (!t) return MCU_HAL_EINVAL;
    memset(t, 0, sizeof(*t));
    if (!service || !service->initialized || !hardware || !hardware->set_ready || !hardware->selected ||
        !hardware->rx_ready || !hardware->read_byte || !hardware->tx_ready ||
        !hardware->write_byte || !hardware->faults || !hardware->restart ||
        !hardware->stop) return MCU_HAL_EINVAL;
    t->service = service; t->hw = *hardware; t->initialized = true;
    return prepare(t);
}

static void service_inputs(pe_spi_transport_t *t)
{
    bool armed = t->service->armed;
    pe_service_inputs(t->service);
    if (armed && !t->service->armed && (t->selected || t->hw.selected(t->hw.context)))
        t->invalid = true;
}

void pe_spi_transport_poll(pe_spi_transport_t *t)
{
    bool selected;
    size_t budget;
    if (!t || !t->initialized) return;
    selected = t->hw.selected(t->hw.context);
    /* Lease progression is independent of CS traffic. With no complete frame
     * accepted during CS, this can only service time/safe-state recovery there.
     * Native safe recovery may consume time: the current wire frame is then
     * invalidated rather than promising continued transport timing.
     */
    {
        bool armed = t->service->armed;
        mcu_hal_tick_t now;
        mcu_hal_status_t time_status = mcu_hal_time_now(&now);
        bool due = t->service->pending || time_status != MCU_HAL_OK ||
            (armed && mcu_hal_timeout_expired(now, t->service->activity,
                                             t->service->profile.lease_ticks));
        if (due) {
            ready(t, false);
            pe_service(t->service);
            if (armed && !t->service->armed && (selected || t->selected)) t->invalid = true;
        }
    }
    if (!t->ready && !t->selected) {
        service_inputs(t);
        if (!selected) (void)prepare(t);
        return;
    }
    if (selected && !t->selected) {
        t->selected = true;
        ready(t, false);
    }
    if (t->hw.faults(t->hw.context)) t->invalid = true;
    /* Drain the final received byte before closing an observed CS frame.
     * 49 iterations suffice to detect an oversize frame; extra bytes are
     * discarded by restart after CS. This is a work budget, not elapsed time.
     */
    budget = PE_FRAME_SIZE + 1u;
    while (budget-- && t->hw.rx_ready(t->hw.context)) {
        uint8_t byte = t->hw.read_byte(t->hw.context);
        if (!t->selected) t->invalid = true;
        if (t->rx_count < PE_FRAME_SIZE) t->rx[t->rx_count] = byte;
        else t->invalid = true;
        if (t->rx_count <= PE_FRAME_SIZE) ++t->rx_count;
        fill_tx(t);
    }
    if (t->hw.rx_ready(t->hw.context) || t->hw.faults(t->hw.context)) t->invalid = true;
    if (t->selected) {
        fill_tx(t);
        /* A final write can itself latch a transport error. Do not authorize
         * execution using a faults snapshot taken before that write. */
        if (t->hw.faults(t->hw.context)) t->invalid = true;
        if (!selected) {
            t->selected = false;
            if (t->invalid || t->rx_count != PE_FRAME_SIZE || t->tx_count != PE_FRAME_SIZE) {
                ++t->rejected_frames;
                pe_spi_submit_frame(t->service, NULL, 0);
            } else {
                ++t->completed_frames;
                pe_spi_submit_frame(t->service, t->rx, PE_FRAME_SIZE);
            }
            pe_service(t->service);
            (void)prepare(t);
        }
    } else if (t->invalid) {
        /* An entire CS pulse missed by polling is never inferred from bytes.
         * Target/host timing must guarantee observation of both CS phases.
         */
        ++t->rejected_frames;
        pe_spi_submit_frame(t->service, NULL, 0);
        (void)prepare(t);
    }
    /* Bounded input acquisition continues without host commands and during a
     * long CS frame. Drain/preload SPI first. A target must budget this provider
     * step (including vendor foreground processing) against max_poll_us.
     */
    service_inputs(t);
}

bool pe_spi_transport_ready(const pe_spi_transport_t *t)
{
    return t && t->initialized && t->ready && t->status == MCU_HAL_OK;
}

void pe_spi_transport_stop(pe_spi_transport_t *t)
{
    if (!t || !t->initialized) return;
    t->hw.stop(t->hw.context);
    ready(t, false); t->selected = false; t->initialized = false;
    t->status = MCU_HAL_ESTATE;
    /* This stops only wire ownership; caller must explicitly DISARM/safely
     * close peripheral ownership before destroying the service or its clock.
     */
}

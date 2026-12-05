/* Independent transport boundary review, using the service's native stub HAL. */
#define main pe_review_service_fixture_entry
#include "test_port_extender.c"
#undef main
#include "pe_spi_transport.h"

typedef struct {
    bool cs, ready, enabled, late_tx_fault;
    unsigned faults, resets, close_fault_reads;
    mcu_hal_status_t restart_status;
    uint8_t rx[PE_FRAME_SIZE + 1u];
    size_t rx_write, rx_read, queued, shifted;
} review_hw_t;

static void review_ready(void *c, bool value) { ((review_hw_t *)c)->ready = value; }
static bool review_selected(void *c) { return ((review_hw_t *)c)->cs; }
static bool review_rx_ready(void *c)
{
    review_hw_t *h = c; return h->rx_read < h->rx_write;
}
static uint8_t review_read(void *c)
{
    review_hw_t *h = c; assert(h->rx_read < h->rx_write);
    return h->rx[h->rx_read++];
}
static bool review_tx_ready(void *c)
{
    review_hw_t *h = c;
    /* Exercise an adapter which discovers a delayed final-TX failure when
     * its last write becomes possible after the normal fault check. This is
     * an adversarial callback-contract test, not a model of silicon timing.
     */
    if (h->late_tx_fault && h->queued == PE_FRAME_SIZE - 1u)
        return !h->cs && h->close_fault_reads >= 2u;
    return h->enabled && h->queued - h->shifted < 2u;
}
static void review_write(void *c, uint8_t byte)
{
    review_hw_t *h = c; (void)byte;
    assert(review_tx_ready(c));
    ++h->queued;
    if (h->late_tx_fault && h->queued == PE_FRAME_SIZE) h->faults = 1u;
}
static uint32_t review_faults(void *c)
{
    review_hw_t *h = c;
    if (!h->cs) ++h->close_fault_reads;
    return h->faults;
}
static mcu_hal_status_t review_restart(void *c)
{
    review_hw_t *h = c; assert(!h->cs && !h->ready);
    ++h->resets;
    h->rx_write = h->rx_read = h->queued = h->shifted = 0u;
    h->faults = h->close_fault_reads = 0u;
    h->enabled = h->restart_status == MCU_HAL_OK;
    return h->restart_status;
}
static void review_stop(void *c) { ((review_hw_t *)c)->enabled = false; }
static void review_setup(pe_t *pe, pe_spi_transport_t *t, review_hw_t *h)
{
    const pe_spi_hw_t ops = {h, review_ready, review_selected, review_rx_ready,
        review_read, review_tx_ready, review_write, review_faults,
        review_restart, review_stop};
    setup(pe); memset(h, 0, sizeof(*h));
    assert(pe_spi_transport_init(t, pe, &ops) == MCU_HAL_OK);
    assert(h->ready && h->queued == 2u);
}
static void review_begin(pe_spi_transport_t *t, review_hw_t *h)
{
    assert(h->ready); h->cs = true; h->close_fault_reads = 0u;
    pe_spi_transport_poll(t); assert(!h->ready);
}
static void review_bytes(pe_spi_transport_t *t, review_hw_t *h,
                         uint8_t op, uint32_t seq, uint32_t arg)
{
    uint8_t req[PE_FRAME_SIZE]; size_t i;
    pe_make_request(req, op, 123u, seq, arg);
    for (i = 0u; i < sizeof(req); ++i) {
        assert(h->rx_write < sizeof(h->rx));
        if (h->shifted < h->queued) ++h->shifted;
        h->rx[h->rx_write++] = req[i];
        pe_spi_transport_poll(t);
    }
}
static void review_frame(pe_spi_transport_t *t, review_hw_t *h,
                         uint8_t op, uint32_t seq, uint32_t arg)
{
    review_begin(t, h); review_bytes(t, h, op, seq, arg);
    h->cs = false; pe_spi_transport_poll(t);
}
static void test_expiry_at_selection(void)
{
    pe_t pe; pe_spi_transport_t t; review_hw_t h;
    review_setup(&pe, &t, &h);
    review_frame(&t, &h, PE_ARM, 1u, 0u);
    review_frame(&t, &h, PE_GPIO_WRITE, 2u, 1u);
    ticks = 100u; review_begin(&t, &h);
    assert(!pe.armed && !level && pe.health == PE_EXPIRED);
    review_bytes(&t, &h, PE_ARM, 3u, 0u);
    h.cs = false; pe_spi_transport_poll(&t);
    assert(h.ready && !pe.armed && pe.accepted_sequence == 2u);
    review_frame(&t, &h, PE_ARM, 3u, 0u);
    assert(pe.armed && pe.applied_sequence == 3u);
}
static void test_idle_expiry_refreshes_reply(void)
{
    pe_t pe; pe_spi_transport_t t; review_hw_t h;
    review_setup(&pe, &t, &h);
    review_frame(&t, &h, PE_ARM, 1u, 0u);
    assert((t.tx[6] & PE_FLAG_ARMED) != 0u);
    ticks = 100u; pe_spi_transport_poll(&t);
    assert(h.ready && !pe.armed && pe.health == PE_EXPIRED);
    assert((t.tx[6] & PE_FLAG_ARMED) == 0u && t.tx[7] == PE_EXPIRED);
    assert(pe_read_u32(t.tx + 44) == pe_crc32(t.tx, 44));
    assert(t.tx[4] == PE_OK && t.tx[5] == PE_APPLIED);
}
static void test_restart_failure_keeps_lease_live(void)
{
    pe_t pe; pe_spi_transport_t t; review_hw_t h;
    review_setup(&pe, &t, &h);
    review_frame(&t, &h, PE_ARM, 1u, 0u);
    h.restart_status = MCU_HAL_ETIMEOUT;
    review_frame(&t, &h, PE_GPIO_WRITE, 2u, 1u);
    assert(!h.ready && !h.enabled && pe.armed && level);
    ticks = 100u; h.cs = true; pe_spi_transport_poll(&t);
    assert(!pe.armed && !level && pe.health == PE_EXPIRED && !h.ready);
    h.cs = false; h.restart_status = MCU_HAL_OK; pe_spi_transport_poll(&t);
    assert(h.ready && !level && !pe.armed && t.tx[7] == PE_EXPIRED);
}
static void test_fault_during_final_fill_rejects(void)
{
    pe_t pe; pe_spi_transport_t t; review_hw_t h;
    review_setup(&pe, &t, &h);
    review_frame(&t, &h, PE_ARM, 1u, 0u);
    h.late_tx_fault = true;
    review_frame(&t, &h, PE_GPIO_WRITE, 2u, 1u);
    assert(t.rejected_frames == 1u);
    assert(pe.accepted_sequence == 1u && !level);
}
int main(void)
{
    test_expiry_at_selection();
    test_idle_expiry_refreshes_reply();
    test_restart_failure_keeps_lease_live();
    test_fault_during_final_fill_rejects();
    puts("Shared transport review: 4 boundary groups PASS (host only)");
    return 0;
}

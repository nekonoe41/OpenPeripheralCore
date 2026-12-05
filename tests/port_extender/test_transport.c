/* The service regression fixture supplies the real native-HAL stub bindings. */
#define main pe_service_regression_entry
#include "test_port_extender.c"
#undef main
#include "pe_spi_transport.h"

#define FIFO_CAPACITY 2u
typedef struct {
    bool cs, enabled, ready;
    unsigned ready_changes, resets, stops, faults;
    uint8_t rx[128], tx[128], wire[128];
    size_t rx_read, rx_write, tx_read, tx_write, wire_count;
    mcu_hal_status_t restart_status;
} fake_spi_t;

static void hw_ready(void *c, bool value)
{
    fake_spi_t *h = c;
    if (h->ready != value) ++h->ready_changes;
    h->ready = value;
}
static bool hw_selected(void *c) { return ((fake_spi_t *)c)->cs; }
static bool hw_rx_ready(void *c)
{
    fake_spi_t *h = c; return h->rx_read < h->rx_write;
}
static uint8_t hw_read(void *c)
{
    fake_spi_t *h = c; assert(h->rx_read < h->rx_write);
    return h->rx[h->rx_read++];
}
static bool hw_tx_ready(void *c)
{
    fake_spi_t *h = c;
    return h->enabled && h->tx_write - h->tx_read < FIFO_CAPACITY;
}
static void hw_write(void *c, uint8_t byte)
{
    fake_spi_t *h = c; assert(hw_tx_ready(c) && h->tx_write < sizeof(h->tx));
    h->tx[h->tx_write++] = byte;
}
static uint32_t hw_faults(void *c) { return ((fake_spi_t *)c)->faults; }
static mcu_hal_status_t hw_restart(void *c)
{
    fake_spi_t *h = c; assert(!h->cs && !h->ready);
    ++h->resets;
    h->rx_read = h->rx_write = h->tx_read = h->tx_write = h->wire_count = 0;
    h->faults = 0; h->enabled = h->restart_status == MCU_HAL_OK;
    return h->restart_status;
}
static void hw_stop(void *c)
{
    fake_spi_t *h = c; ++h->stops; h->enabled = false;
}
static pe_spi_hw_t hardware(fake_spi_t *h)
{
    pe_spi_hw_t ops = {h, hw_ready, hw_selected, hw_rx_ready, hw_read,
                      hw_tx_ready, hw_write, hw_faults, hw_restart, hw_stop};
    return ops;
}
static void link_setup(pe_t *pe, pe_spi_transport_t *t, fake_spi_t *h)
{
    pe_spi_hw_t ops;
    setup(pe); memset(h, 0, sizeof(*h)); ops = hardware(h);
    assert(pe_spi_transport_init(t, pe, &ops) == MCU_HAL_OK);
    assert(h->ready && pe_spi_transport_ready(t) && h->tx_write == 2);
}
static void clock_byte(fake_spi_t *h, uint8_t input)
{
    assert(h->cs && h->enabled && h->rx_write < sizeof(h->rx));
    if (h->tx_read < h->tx_write) h->wire[h->wire_count++] = h->tx[h->tx_read++];
    else { h->wire[h->wire_count++] = 0; h->faults |= 1; }
    h->rx[h->rx_write++] = input;
}
static void begin(fake_spi_t *h, pe_spi_transport_t *t)
{
    assert(h->ready); h->cs = true; pe_spi_transport_poll(t);
    assert(!h->ready && !pe_spi_transport_ready(t));
}
static void frame(pe_t *pe, pe_spi_transport_t *t, fake_spi_t *h,
                  uint8_t op, uint32_t seq, uint32_t arg, size_t length)
{
    uint8_t req[PE_FRAME_SIZE]; size_t i;
    (void)pe;
    pe_make_request(req, op, 123, seq, arg); begin(h, t);
    for (i = 0; i < length; ++i) {
        clock_byte(h, i < PE_FRAME_SIZE ? req[i] : 0);
        pe_spi_transport_poll(t);
    }
    h->cs = false; pe_spi_transport_poll(t);
    assert(h->ready);
}
static void test_pipeline(void)
{
    pe_t pe; pe_spi_transport_t t; fake_spi_t h;
    uint8_t req[PE_FRAME_SIZE], expected[PE_FRAME_SIZE]; unsigned changes; size_t i;
    link_setup(&pe, &t, &h);
    changes = h.ready_changes;
    for (i = 0; i < 100; ++i) pe_spi_transport_poll(&t);
    assert(h.ready_changes == changes); /* No READY pulses in idle polling. */
    pe_spi_snapshot_reply(&pe, expected);
    pe_make_request(req, PE_ARM, 123, 1, 0); begin(&h, &t);
    for (i = 0; i < sizeof(req); ++i) { clock_byte(&h, req[i]); pe_spi_transport_poll(&t); }
    assert(memcmp(h.wire, expected, PE_FRAME_SIZE) == 0);
    assert(!pe.armed && pe.accepted_sequence == 0);
    h.cs = false; pe_spi_transport_poll(&t);
    assert(pe.armed && pe.applied_sequence == 1 && t.completed_frames == 1 && h.ready);
    frame(&pe, &t, &h, PE_GPIO_WRITE, 2, 1, PE_FRAME_SIZE);
    assert(level && pe.applied_sequence == 2);
    changes = writes;
    frame(&pe, &t, &h, PE_GPIO_WRITE, 2, 1, PE_FRAME_SIZE);
    assert(writes == changes && pe.applied_sequence == 2);
    frame(&pe, &t, &h, PE_ADC_READ, 3, 0, PE_FRAME_SIZE);
    assert(conversions == 1 && pe.applied_sequence == 3);
}
static void test_frame_errors(void)
{
    pe_t pe; pe_spi_transport_t t; fake_spi_t h;
    uint8_t req[PE_FRAME_SIZE]; size_t i; unsigned rejected;
    link_setup(&pe, &t, &h); frame(&pe, &t, &h, PE_ARM, 1, 0, PE_FRAME_SIZE);
    frame(&pe, &t, &h, PE_GPIO_WRITE, 2, 1, 0);
    frame(&pe, &t, &h, PE_GPIO_WRITE, 2, 1, 1);
    frame(&pe, &t, &h, PE_GPIO_WRITE, 2, 1, 47);
    frame(&pe, &t, &h, PE_GPIO_WRITE, 2, 1, 49);
    assert(t.rejected_frames == 4 && !level && pe.accepted_sequence == 1);
    pe_make_request(req, PE_GPIO_WRITE, 123, 2, 1); begin(&h, &t);
    for (i = 0; i < sizeof(req); ++i) { clock_byte(&h, req[i]); pe_spi_transport_poll(&t); }
    h.faults = 1; h.cs = false; pe_spi_transport_poll(&t);
    assert(t.rejected_frames == 5 && !level && pe.accepted_sequence == 1);
    /* Simulate a complete CS pulse the polling owner did not observe. */
    rejected = t.rejected_frames;
    memcpy(h.rx, req, sizeof(req)); h.rx_write = sizeof(req); h.rx_read = 0;
    pe_spi_transport_poll(&t);
    assert(t.rejected_frames == rejected + 1 && pe.accepted_sequence == 1 && !level);
    frame(&pe, &t, &h, PE_GPIO_WRITE, 2, 1, PE_FRAME_SIZE);
    assert(level && pe.applied_sequence == 2); /* Reusable after errors. */
}
static void test_final_rx_and_expiration(void)
{
    pe_t pe; pe_spi_transport_t t; fake_spi_t h;
    uint8_t req[PE_FRAME_SIZE]; size_t i;
    link_setup(&pe, &t, &h); frame(&pe, &t, &h, PE_ARM, 1, 0, PE_FRAME_SIZE);
    pe_make_request(req, PE_GPIO_WRITE, 123, 2, 1); begin(&h, &t);
    for (i = 0; i < PE_FRAME_SIZE - 1; ++i) { clock_byte(&h, req[i]); pe_spi_transport_poll(&t); }
    clock_byte(&h, req[PE_FRAME_SIZE - 1]);
    h.cs = false; pe_spi_transport_poll(&t); /* Drain final RX even after SS rose. */
    assert(level && pe.applied_sequence == 2);
    begin(&h, &t); ticks = 100; pe_spi_transport_poll(&t);
    assert(!level && !pe.armed && pe.health == PE_EXPIRED && !h.ready);
    h.cs = false; pe_spi_transport_poll(&t);
    assert(h.ready && t.rejected_frames == 1);
    assert(pe.applied_sequence == 2); /* No retroactive result rewrite. */
}
static void test_startup_and_faults(void)
{
    pe_t pe; pe_spi_transport_t t; fake_spi_t h; pe_spi_hw_t ops;
    setup(&pe); memset(&h, 0, sizeof(h)); ops = hardware(&h);
    h.cs = true;
    assert(pe_spi_transport_init(&t, &pe, &ops) == MCU_HAL_EBUSY && !h.ready);
    h.cs = false; pe_spi_transport_poll(&t); assert(h.ready);
    pe_spi_transport_stop(&t); assert(!h.ready && !h.enabled && !t.initialized);
    memset(&h, 0, sizeof(h)); ops = hardware(&h); h.restart_status = MCU_HAL_ETIMEOUT;
    assert(pe_spi_transport_init(&t, &pe, &ops) == MCU_HAL_ETIMEOUT);
    assert(!h.ready && !h.enabled);
    h.restart_status = MCU_HAL_OK; pe_spi_transport_poll(&t); assert(h.ready);
    ops.set_ready = NULL; assert(pe_spi_transport_init(&t, &pe, &ops) == MCU_HAL_EINVAL);
}
int main(void)
{
    test_pipeline(); test_frame_errors(); test_final_rx_and_expiration(); test_startup_and_faults();
    puts("SPI transport: 4 integration groups PASS (FIFO model; timing/HIL NOT_RUN)");
    return 0;
}

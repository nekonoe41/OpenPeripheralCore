#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <xc.h>
#include "ck_mtch2120_i2c.h"

volatile ck_mtch_con_t ck_mtch_con;
volatile ck_mtch_stat_t ck_mtch_stat;
volatile uint16_t I2C1CONH, I2C1BRG, I2C1TRN, I2C1RCV;
volatile uint16_t PORTB, PORTD, TRISB, ANSELB;
volatile ck_mtch_pmd_t PMD1bits;
volatile ck_mtch_iec_t IEC1bits;
static mcu_hal_tick_t ticks;
static bool platform_ok;
static unsigned events[128], event_count, tx_count, rx_count, ack_count;
static uint8_t sent[32], received[24], acks[24];
static unsigned hold_event, nack_transmit;
enum { RESET, START, RESTART, TX, RX, ACK, STOP };

static mcu_hal_tick_t now(void) { return ticks; }
bool ck_hal_platform_is_ready(void) { return platform_ok; }

void ck_mtch_hook(unsigned event)
{
    assert(event_count < sizeof(events)/sizeof(events[0]));
    events[event_count++] = event;
    if (event == TX) {
        assert(tx_count < sizeof(sent));
        sent[tx_count++] = (uint8_t)I2C1TRN;
        I2C1STATbits.ACKSTAT = tx_count == nack_transmit;
        I2C1STATbits.TBF = I2C1STATbits.TRSTAT = event == hold_event;
    } else if (event == START && event != hold_event) I2C1CONLbits.SEN = 0;
    else if (event == RESTART && event != hold_event) I2C1CONLbits.RSEN = 0;
    else if (event == STOP && event != hold_event) I2C1CONLbits.PEN = 0;
    else if (event == RX) {
        I2C1CONLbits.RCEN = event == hold_event;
        I2C1STATbits.RBF = event != hold_event;
        if (event != hold_event) I2C1RCV = received[rx_count++];
    } else if (event == ACK) {
        I2C1STATbits.RBF = 0;
        acks[ack_count++] = (uint8_t)I2C1CONLbits.ACKDT;
        if (event != hold_event) I2C1CONLbits.ACKEN = 0;
    }
}

static void setup(ck_mtch2120_i2c_t *b, mtch2120_transport_t *t)
{
    const mcu_hal_time_source_t clock = {now, 1};
    ticks = 0; platform_ok = true;
    ck_mtch_con.value = ck_mtch_stat.value = 0;
    I2C1CONH = I2C1BRG = I2C1TRN = I2C1RCV = 0;
    PORTB = 0x0300; PORTD = 4; TRISB = 0; ANSELB = 0xffff;
    event_count = tx_count = rx_count = ack_count = 0;
    hold_event = 99; nack_transmit = 0;
    memset(sent, 0, sizeof(sent)); memset(acks, 0, sizeof(acks));
    received[0] = 0x0b; received[1] = 0x10; received[2] = 0xa5;
    mcu_hal_time_unbind();
    assert(mcu_hal_time_bind(&clock) == MCU_HAL_OK);
    assert(ck_mtch2120_i2c_initialize(b, 500000, t) == MCU_HAL_OK);
    assert(I2C1BRG == 18 && I2C1CONLbits.I2CEN && I2C1CONLbits.DISSLW);
    assert((ANSELB & 0x0300) == 0 && (TRISB & 0x0300) == 0x0300);
    ticks = 300000;
}

static mtch2120_bus_status_t step(mtch2120_transport_t *t)
{
    unsigned before = event_count;
    mtch2120_bus_status_t s = t->poll(t->context);
    /* One new bus command/reset at most; no polling loop hidden inside. */
    assert(event_count <= before + 1);
    return s;
}

static mtch2120_bus_status_t drain(mtch2120_transport_t *t)
{
    mtch2120_bus_status_t s = MTCH2120_BUS_PENDING;
    unsigned count;
    for (count = 0; count < 100 && s == MTCH2120_BUS_PENDING; ++count) {
        ++ticks;
        s = step(t);
    }
    assert(s != MTCH2120_BUS_PENDING);
    return s;
}

static void test_wire_and_cs(void)
{
    ck_mtch2120_i2c_t b;
    mtch2120_transport_t t;
    uint8_t tx[] = {0x01, 0x02}, rx[3] = {0};
    const unsigned expected[] = {RESET, START, TX, TX, TX, RESTART, TX,
                                  RX, ACK, RX, ACK, RX, ACK, STOP};
    unsigned before;
    setup(&b, &t);
    PORTD = 0;
    assert(t.start(t.context, 0x20, tx, 2, rx, 3) == MTCH2120_BUS_PENDING);
    /* SPI can stay selected through its 384 ms frame: independently progress
     * one I2C phase per poll instead of starving the touch backend. */
    before = event_count;
    assert(step(&t) == MTCH2120_BUS_PENDING && event_count == before + 1);
    assert(drain(&t) == MTCH2120_BUS_OK);
    assert(event_count == sizeof(expected)/sizeof(expected[0]));
    assert(memcmp(events, expected, sizeof(expected)) == 0);
    assert(tx_count == 4 && sent[0] == 0x40 && sent[1] == 1 &&
           sent[2] == 2 && sent[3] == 0x41);
    assert(rx[0] == 0x0b && rx[1] == 0x10 && rx[2] == 0xa5);
    assert(ack_count == 3 && acks[0] == 0 && acks[1] == 0 && acks[2] == 1);
    assert(!b.busy && b.tx == NULL && b.rx == NULL);
    /* A write includes a STOP and never a repeated START. */
    setup(&b, &t);
    { const uint8_t write[] = {0x12, 0x03, 25};
      assert(t.start(t.context, 0x21, write, 3, NULL, 0) == MTCH2120_BUS_PENDING);
      assert(drain(&t) == MTCH2120_BUS_OK);
      assert(tx_count == 4 && sent[0] == 0x42 && sent[3] == 25);
      for (before = 0; before < event_count; ++before) assert(events[before] != RESTART);
      assert(events[event_count - 1] == STOP); }
}

static void test_nack_and_faults(void)
{
    ck_mtch2120_i2c_t b;
    mtch2120_transport_t t;
    const uint8_t tx[] = {0, 0};
    uint8_t rx;
    unsigned n;
    for (n = 1; n <= 4; ++n) {
        setup(&b, &t);
        nack_transmit = n;
        assert(t.start(t.context, 0x20, tx, 2, &rx, 1) == MTCH2120_BUS_PENDING);
        assert(drain(&t) == MTCH2120_BUS_NACK);
        assert(events[event_count-2] == STOP && events[event_count-1] == RESET);
        assert(!b.busy && I2C1CONLbits.I2CEN && I2C1BRG == 18);
        nack_transmit = 0;
        assert(t.start(t.context, 0x20, tx, 2, &rx, 1) == MTCH2120_BUS_PENDING);
        assert(drain(&t) == MTCH2120_BUS_OK);
    }
    for (n = 0; n < 3; ++n) {
        setup(&b, &t);
        assert(t.start(t.context, 0x20, tx, 2, &rx, 1) == MTCH2120_BUS_PENDING);
        if (n == 0) I2C1STATbits.BCL = 1;
        if (n == 1) I2C1STATbits.IWCOL = 1;
        if (n == 2) I2C1STATbits.I2COV = 1;
        assert(step(&t) == (n == 2 ? MTCH2120_BUS_IO : MTCH2120_BUS_ARBITRATION));
        assert(!b.busy && I2C1STAT == 0 && I2C1CONLbits.I2CEN);
    }
}

static void test_stalls_and_cancel(void)
{
    ck_mtch2120_i2c_t b;
    mtch2120_transport_t t;
    const uint8_t tx[] = {0, 0};
    uint8_t rx;
    unsigned n, i;
    const unsigned holds[] = {START, RESTART, TX, RX, ACK, STOP};
    for (n = 0; n < sizeof(holds)/sizeof(holds[0]); ++n) {
        setup(&b, &t);
        hold_event = holds[n];
        assert(t.start(t.context, 0x20, tx, 2, &rx, 1) == MTCH2120_BUS_PENDING);
        for (i = 0; i < 30; ++i) assert(step(&t) == MTCH2120_BUS_PENDING);
        ticks = 800000;
        assert(step(&t) == MTCH2120_BUS_TIMEOUT);
        assert(!b.busy && I2C1CONLbits.I2CEN && (I2C1CONL & 0x001f) == 0);
    }
    setup(&b, &t);
    ticks = UINT32_MAX - 99;
    assert(t.start(t.context, 0x20, tx, 2, &rx, 1) == MTCH2120_BUS_PENDING);
    PORTB = 0; ticks = 499899;
    assert(step(&t) == MTCH2120_BUS_PENDING);
    ticks = 499900;
    assert(step(&t) == MTCH2120_BUS_TIMEOUT);
    setup(&b, &t);
    assert(t.start(t.context, 0x20, tx, 2, &rx, 1) == MTCH2120_BUS_PENDING);
    assert(step(&t) == MTCH2120_BUS_PENDING);
    t.cancel(t.context);
    assert(!b.busy && b.rx == NULL && b.tx == NULL);
    i = event_count;
    t.cancel(t.context);
    assert(event_count == i);
    assert(t.start(t.context, 0x20, tx, 2, &rx, 1) == MTCH2120_BUS_PENDING);
    assert(drain(&t) == MTCH2120_BUS_OK);
}

static void test_startup_and_drift(void)
{
    ck_mtch2120_i2c_t b;
    mtch2120_transport_t t;
    const uint8_t tx[] = {0, 0};
    uint8_t rx;
    unsigned count;
    setup(&b, &t);
    ticks = 0;
    assert(t.start(t.context, 0x20, tx, 2, &rx, 1) == MTCH2120_BUS_PENDING);
    count = event_count;
    assert(step(&t) == MTCH2120_BUS_PENDING && event_count == count);
    ticks = 299999;
    assert(step(&t) == MTCH2120_BUS_PENDING && event_count == count);
    ticks = 300000;
    assert(drain(&t) == MTCH2120_BUS_OK);
    setup(&b, &t);
    assert(t.start(t.context, 0x20, tx, 2, &rx, 1) == MTCH2120_BUS_PENDING);
    platform_ok = false;
    assert(step(&t) == MTCH2120_BUS_IO);
    assert(!b.busy);
    setup(&b, &t);
    assert(ck_mtch2120_i2c_initialize(&b, 500000, &t) == MCU_HAL_EBUSY);
    assert(t.start(t.context, 0x40, tx, 2, &rx, 1) == MTCH2120_BUS_IO);
    assert(t.start(t.context, 0x20, tx, 2, NULL, 1) == MTCH2120_BUS_IO);
    assert(t.start(t.context, 0x20, tx, 2, &rx, 1) == MTCH2120_BUS_PENDING);
    ANSELB |= 0x0100;
    assert(step(&t) == MTCH2120_BUS_IO);
}

int main(void)
{
    test_wire_and_cs(); test_nack_and_faults(); test_stalls_and_cancel();
    test_startup_and_drift();
    puts("CK MTCH2120 async I2C register tests: PASS (no physical HIL claim)");
    return 0;
}

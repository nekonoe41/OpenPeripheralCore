#include <xc.h>
#include <string.h>
#include "ck_mtch2120_i2c.h"
#include "ck_platform.h"

/* Exact DFP 1.16.521 p33CK256MP508.h; DS70005349K section 18.
 * At FP=4 MHz, BRG=18 gives approximately 97-98 kHz using Eq18-1 and
 * its 110..150 ns typical delay. This is a bench setting, not measured SCL.
 */
#define CK_MTCH_BRG UINT16_C(18)
#define CK_MTCH_PINS UINT16_C(0x0300)
#define CK_MTCH_SETTLE_TICKS UINT32_C(300000)
#ifndef CK_MTCH2120_I2C_HOOK
#define CK_MTCH2120_I2C_HOOK(event) ((void)(event))
#endif
enum { HOOK_RESET = 0, HOOK_START, HOOK_RESTART, HOOK_TX, HOOK_RX,
       HOOK_ACK, HOOK_STOP };
enum { IDLE, WAIT_BUS, WAIT_START, WAIT_WRITE_ADDRESS, WAIT_TX,
       WAIT_RESTART, WAIT_READ_ADDRESS, WAIT_RX, WAIT_ACK, WAIT_STOP };

static void apply_profile(void)
{
    I2C1CONLbits.I2CEN = 0;
    I2C1CONL = 0;
    I2C1CONH = 0;
    I2C1STAT = 0;
    I2C1BRG = CK_MTCH_BRG;
    I2C1CONLbits.DISSLW = 1; /* standard-mode slew setting */
    I2C1CONLbits.I2CEN = 1;
    CK_MTCH2120_I2C_HOOK(HOOK_RESET);
}

static mtch2120_bus_status_t release(ck_mtch2120_i2c_t *b,
                                    mtch2120_bus_status_t status, bool reset)
{
    if (reset) apply_profile();
    b->busy = false;
    b->state = IDLE;
    b->tx = NULL;
    b->rx = NULL;
    return status;
}

static void cancel(void *context)
{
    ck_mtch2120_i2c_t *b = context;
    if (b && b->initialized && b->busy)
        (void)release(b, MTCH2120_BUS_IO, true);
}

static mtch2120_bus_status_t start(void *context, uint8_t address,
    const uint8_t *tx, size_t tx_length, uint8_t *rx, size_t rx_length)
{
    ck_mtch2120_i2c_t *b = context;
    if (!b || !b->initialized || b->busy ||
        (address != 0x20 && address != 0x21) || !tx ||
        tx_length < 2 || tx_length > 4 || rx_length > 24 ||
        (rx_length && (!rx || tx_length != 2)) ||
        (!rx_length && tx_length < 3)) return MTCH2120_BUS_IO;
    if (!ck_hal_platform_is_ready() || mcu_hal_time_resolution_us() != 1 ||
        mcu_hal_deadline_start(&b->deadline, b->timeout_ticks) != MCU_HAL_OK)
        return MTCH2120_BUS_IO;
    b->address = address;
    b->tx = tx; b->tx_length = tx_length; b->tx_index = 0;
    b->rx = rx; b->rx_length = rx_length; b->rx_index = 0;
    b->completion = MTCH2120_BUS_OK;
    b->state = WAIT_BUS;
    b->busy = true;
    /* Do not launch clocks in start. poll progresses one bounded phase. */
    return MTCH2120_BUS_PENDING;
}

static void transmit(uint8_t byte)
{
    I2C1TRN = byte;
    CK_MTCH2120_I2C_HOOK(HOOK_TX);
}

static bool transmitting(void)
{
    return I2C1STATbits.TBF != 0 || I2C1STATbits.TRSTAT != 0;
}

static void stop(ck_mtch2120_i2c_t *b, mtch2120_bus_status_t completion)
{
    b->completion = completion;
    I2C1CONLbits.PEN = 1;
    b->state = WAIT_STOP;
    CK_MTCH2120_I2C_HOOK(HOOK_STOP);
}

static mtch2120_bus_status_t poll(void *context)
{
    ck_mtch2120_i2c_t *b = context;
    bool expired;
    if (!b || !b->initialized || !b->busy) return MTCH2120_BUS_IO;
    if (!ck_hal_platform_is_ready() || mcu_hal_time_resolution_us() != 1 ||
        I2C1CONLbits.I2CEN == 0 || I2C1BRG != CK_MTCH_BRG ||
        (ANSELB & CK_MTCH_PINS) != 0 || (TRISB & CK_MTCH_PINS) != CK_MTCH_PINS ||
        mcu_hal_deadline_expired(&b->deadline, &expired) != MCU_HAL_OK)
        return release(b, MTCH2120_BUS_IO, true);
    if (expired) return release(b, MTCH2120_BUS_TIMEOUT, true);
    if (I2C1STATbits.BCL || I2C1STATbits.IWCOL)
        return release(b, MTCH2120_BUS_ARBITRATION, true);
    if (I2C1STATbits.I2COV) return release(b, MTCH2120_BUS_IO, true);
    /* I2C and SPI have separate pins. The foreground owner drains SPI first,
     * then progresses one I2C phase even during CS-low. Stalling here for a
     * complete 48-byte 1 kHz SPI frame would starve the I2C deadline. */
    switch (b->state) {
    case WAIT_BUS:
        /* 250 ms is the MTCH typical boot time. Give a 300 ms board startup
         * interval, then probe and report failure; this is not a boot bound. */
        if (!b->settled) {
            mcu_hal_tick_t now;
            if (mcu_hal_time_now(&now) != MCU_HAL_OK)
                return release(b, MTCH2120_BUS_IO, true);
            if (mcu_hal_elapsed(now, b->initialized_at) < CK_MTCH_SETTLE_TICKS) break;
            b->settled = true;
        }
        /* Do not send nine recovery clocks or drive a possibly shared bus. */
        if ((PORTB & CK_MTCH_PINS) != CK_MTCH_PINS ||
            (I2C1CONL & UINT16_C(0x001f)) != 0 || transmitting()) break;
        I2C1CONLbits.SEN = 1;
        b->state = WAIT_START;
        CK_MTCH2120_I2C_HOOK(HOOK_START);
        break;
    case WAIT_START:
        if (I2C1CONLbits.SEN) break;
        transmit((uint8_t)(b->address << 1));
        b->state = WAIT_WRITE_ADDRESS;
        break;
    case WAIT_WRITE_ADDRESS:
        if (transmitting()) break;
        if (I2C1STATbits.ACKSTAT) { stop(b, MTCH2120_BUS_NACK); break; }
        transmit(b->tx[b->tx_index++]);
        b->state = WAIT_TX;
        break;
    case WAIT_TX:
        if (transmitting()) break;
        if (I2C1STATbits.ACKSTAT) { stop(b, MTCH2120_BUS_NACK); break; }
        if (b->tx_index < b->tx_length) transmit(b->tx[b->tx_index++]);
        else if (b->rx_length) {
            I2C1CONLbits.RSEN = 1;
            b->state = WAIT_RESTART;
            CK_MTCH2120_I2C_HOOK(HOOK_RESTART);
        } else stop(b, MTCH2120_BUS_OK);
        break;
    case WAIT_RESTART:
        if (I2C1CONLbits.RSEN) break;
        transmit((uint8_t)((b->address << 1) | 1u));
        b->state = WAIT_READ_ADDRESS;
        break;
    case WAIT_READ_ADDRESS:
        if (transmitting()) break;
        if (I2C1STATbits.ACKSTAT) { stop(b, MTCH2120_BUS_NACK); break; }
        I2C1CONLbits.RCEN = 1;
        b->state = WAIT_RX;
        CK_MTCH2120_I2C_HOOK(HOOK_RX);
        break;
    case WAIT_RX:
        if (!I2C1STATbits.RBF) break;
        b->rx[b->rx_index++] = (uint8_t)I2C1RCV;
        I2C1CONLbits.ACKDT = b->rx_index == b->rx_length ? 1u : 0u;
        I2C1CONLbits.ACKEN = 1;
        b->state = WAIT_ACK;
        CK_MTCH2120_I2C_HOOK(HOOK_ACK);
        break;
    case WAIT_ACK:
        if (I2C1CONLbits.ACKEN) break;
        if (b->rx_index == b->rx_length) stop(b, MTCH2120_BUS_OK);
        else {
            I2C1CONLbits.RCEN = 1;
            b->state = WAIT_RX;
            CK_MTCH2120_I2C_HOOK(HOOK_RX);
        }
        break;
    case WAIT_STOP:
        if (I2C1CONLbits.PEN) break;
        return release(b, b->completion, b->completion != MTCH2120_BUS_OK);
    default: return release(b, MTCH2120_BUS_IO, true);
    }
    return MTCH2120_BUS_PENDING;
}

mcu_hal_status_t ck_mtch2120_i2c_initialize(ck_mtch2120_i2c_t *b,
    mcu_hal_tick_t timeout, mtch2120_transport_t *transport)
{
    if (!b || !transport || !mcu_hal_timeout_is_valid(timeout)) return MCU_HAL_EINVAL;
    if (!ck_hal_platform_is_ready() || !mcu_hal_time_is_bound() ||
        mcu_hal_time_resolution_us() != 1) return MCU_HAL_ESTATE;
    if (I2C1CONLbits.I2CEN) return MCU_HAL_EBUSY;
    memset(b, 0, sizeof(*b));
    b->timeout_ticks = timeout;
    if (mcu_hal_time_now(&b->initialized_at) != MCU_HAL_OK) return MCU_HAL_ESTATE;
    PMD1bits.I2C1MD = 0;
    IEC1bits.MI2C1IE = 0;
    IEC1bits.SI2C1IE = 0;
    ANSELB &= (uint16_t)~CK_MTCH_PINS;
    TRISB |= CK_MTCH_PINS;
    apply_profile();
    b->initialized = true;
    transport->context = b;
    transport->start = start;
    transport->poll = poll;
    transport->cancel = cancel;
    return MCU_HAL_OK;
}

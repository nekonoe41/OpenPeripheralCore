#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ak_normal_extender_internal.h"

void ak_mock_register_reset(void);
static pe_t service;
static pe_spi_transport_t transport;
static uint8_t tx[8], rx[8];
static unsigned tx_count, rx_count;
static bool adc_progress = true;
static uint32_t tick_step = 1u;

uint32_t ak_mock_timer_read(void)
{
    uint32_t result = TMR1;
    if (T1CONbits.ON) TMR1 += tick_step;
    return result;
}
static void fifo_status(void)
{
    SPI1STATbits.SPIRBE = rx_count == 0u;
    SPI1STATbits.SPITBF = tx_count == 8u;
    if (rx_count) SPI1BUF = rx[0];
}
void ak_mock_hook(unsigned event)
{
    switch (event) {
    case AK_NE_SPI_RESET:
        tx_count = rx_count = 0u; SPI1STAT = 0u; fifo_status(); break;
    case AK_NE_SPI_WRITE:
        assert(tx_count < 8u); tx[tx_count++] = (uint8_t)SPI1BUF; fifo_status(); break;
    case AK_NE_SPI_READ:
        assert(rx_count); --rx_count; memmove(rx, rx + 1, rx_count); fifo_status(); break;
    case AK_NE_CLOCK_WAIT:
        OSCCTRLbits.PLL1RDY = 1u;
        PLL1CONbits.DIVSWEN = PLL1CONbits.OSWEN = 0u;
        PLL1CONbits.FOUTSWEN = PLL1CONbits.PLLSWEN = 0u;
        PLL1CONbits.CLKRDY = 1u;
        CLK6CONbits.DIVSWEN = CLK6CONbits.OSWEN = 0u;
        CLK6CONbits.CLKRDY = 1u;
        break;
    case AK_NE_ADC_POWER: if (adc_progress) AD1CONbits.ADRDY = 1u; break;
    case AK_NE_ADC_TRIGGER:
        if (adc_progress) { AD1CH0DATA = 2048u; AD1STATbits.CH0RDY = 1u; }
        break;
    default: assert(0);
    }
}
static void reset(void)
{
    ak_normal_extender_shutdown(); ak_mock_register_reset();
    /* Model the real reset's input directions, not zeroed host storage. */
    TRISA = TRISB = TRISC = TRISD = UINT32_MAX;
    tx_count = rx_count = 0u; adc_progress = true; tick_step = 1u;
    CLK1CONbits.COSC = 1u; CLK1CONbits.CLKRDY = 1u;
    PORTB = 4u; SPI1STATbits.SPIRBE = 1u; /* J17/8 SS is high */
}
static void request(uint8_t op, uint32_t session, uint32_t seq, uint32_t arg)
{
    uint8_t frame[PE_FRAME_SIZE]; unsigned i;
    pe_make_request(frame, op, session, seq, arg);
    PORTB &= ~4u; ak_normal_extender_poll(&transport);
    assert(!(LATB & 2u)); /* READY J17/9 low during frame */
    for (i = 0; i < PE_FRAME_SIZE; ++i) {
        assert(tx_count && rx_count < 8u);
        --tx_count; memmove(tx, tx + 1, tx_count);
        rx[rx_count++] = frame[i]; fifo_status();
        ak_normal_extender_poll(&transport);
    }
    PORTB |= 4u; ak_normal_extender_poll(&transport);
    assert(pe_spi_transport_ready(&transport) && (LATB & 2u));
}
static void boot(void)
{
    assert(ak_normal_extender_initialize_host_session(&ak_normal_extender_board,
            &service, &transport) == MCU_HAL_OK);
}
int main(void)
{
    ak_normal_extender_board_t b;
    uint16_t raw;
    reset(); PORTB = 0u; boot(); /* Host holds CS through target reset. */
    assert(T1CONbits.ON && !SPI1CON1bits.ON && !(LATB & 2u));
    assert(!service.armed && service.session == 0u && !(LATC & 0x18u));
    ak_normal_extender_poll(&transport);
    assert(!pe_spi_transport_ready(&transport) && transport.completed_frames == 0u);
    PORTB = 4u; ak_normal_extender_poll(&transport);
    assert(pe_spi_transport_ready(&transport) && SPI1CON1bits.ON);
    assert(transport.completed_frames == 0u && !service.armed);
    reset(); boot();
    assert(service.session == 0u && !service.armed && service.safe_confirmed);
    assert(service.host_session && (service.next_reply[6] & PE_FLAG_NEEDS_SESSION));
    assert(ak_normal_extender_board.profile.lease_ticks == 2500000u);
    assert(RPINR10bits.SS1R == 19u && RPINR10bits.SCK1R == 20u && RPINR10bits.SDI1R == 26u);
    assert((RPOR6 & 0x7fu) == 13u); /* MISO RB8 is MC106-only RP25 */
    assert((TRISB & 0x20cu) == 0x20cu && !(TRISB & 0x102u));
    assert((ANSELB & 0x30eu) == 0u && !(ODCB & 0x30eu));
    assert((ANSELA & 0x80u) && (TRISA & 0x80u));
    assert(AD1CH0CONbits.PINSEL == 6u && AD1CH0CONbits.SAMC == 7u);
    assert(!(LATC & 0x18u) && !(TRISC & 0x18u) && !CCP1CON1bits.ON);
    assert((TRISA & 3u) == 3u); /* PKOB4 RA0/RA1 left untouched */
    request(PE_ARM, 123u, 1u, 0u);
    assert(!service.armed && service.session == 0u);
    request(PE_SESSION, 123u, 0u, 0u);
    assert(service.session == 123u && !service.armed);
    request(PE_ARM, 123u, 1u, 0u); assert(service.armed);
    request(PE_GPIO_WRITE, 123u, 2u, 1u); assert(LATC & 8u); /* LED0 */
    request(PE_PWM_DUTY, 123u, 3u, 250000u);
    request(PE_PWM_START, 123u, 4u, 0u);
    assert(CCP1CON1bits.ON && CCP1PR == 3999u && CCP1RB == 1000u);
    assert((RPOR9 & 0x7fu) == 24u); /* LED1 RC4/RP37 -> OCM1 */
    assert(mcu_hal_adc_read_raw(0u, 0u, &raw) == MCU_HAL_OK && raw == 2048u);
    request(PE_SESSION, 456u, 0u, 0u);
    assert(service.session == 123u); /* no in-place host rekey */
    TMR1 = service.activity + ak_normal_extender_board.profile.lease_ticks;
    ak_normal_extender_poll(&transport);
    assert(!service.armed && !(LATC & 0x18u) && !CCP1CON1bits.ON);
    ak_normal_extender_shutdown();
    assert(!SPI1CON1bits.ON && (TRISB & 0x100u) && !(LATB & 2u));
    reset(); boot(); /* New physical boot returns to needs-session safely */
    assert(service.session == 0u && !service.armed && !(LATC & 0x18u));
    assert(ak_ne_pin_valid(12u) && ak_ne_pin_valid(28u) && ak_ne_pin_valid(44u) && ak_ne_pin_valid(61u));
    assert(!ak_ne_pin_valid(13u) && !ak_ne_pin_valid(29u) && !ak_ne_pin_valid(45u) && !ak_ne_pin_valid(62u));
    assert(ak_ne_pps_output(44u, 13u) && ((RPOR10 >> 24) & 0x7fu) == 13u);
    assert(ak_ne_pps_output(61u, 13u) && (RPOR15 & 0x7fu) == 13u);
    reset(); b = ak_normal_extender_board; b.sdi_rp = b.sdo_rp;
    assert(ak_normal_extender_initialize_host_session(&b, &service, &transport) == MCU_HAL_EINVAL);
    assert(!T1CONbits.ON && !SPI1CON1bits.ON);
    reset(); adc_progress = false; tick_step = 1000u;
    assert(ak_normal_extender_initialize_host_session(&ak_normal_extender_board,
            &service, &transport) == MCU_HAL_ETIMEOUT);
    assert(!T1CONbits.ON && !SPI1CON1bits.ON && !AD1CONbits.ON && !(LATB & 2u));
    puts("AK MC106 EV74H48A/EV02G02A register/transport regression PASS (not HIL)");
    return 0;
}

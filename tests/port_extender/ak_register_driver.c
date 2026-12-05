#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "ak_normal_extender_internal.h"

void ak_mock_register_reset(void);
static uint8_t tx[8], rx[8], captured[PE_FRAME_SIZE + 8u];
static unsigned tx_count, rx_count, captured_count, hook_count;
static bool clock_progress = true, adc_progress = true, rx_stuck;
static uint32_t tick_step = 1u;
static pe_t service;
static pe_spi_transport_t transport;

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
    ++hook_count;
    switch (event) {
    case AK_NE_SPI_RESET:
        tx_count = rx_count = 0u; SPI1STAT = 0u; fifo_status();
        if (rx_stuck) SPI1STATbits.SPIRBE = 0u;
        break;
    case AK_NE_SPI_WRITE:
        assert(tx_count < 8u); tx[tx_count++] = (uint8_t)SPI1BUF; fifo_status(); break;
    case AK_NE_SPI_READ:
        if (rx_stuck) { SPI1STATbits.SPIRBE = 0u; break; }
        assert(rx_count); --rx_count; memmove(rx, rx + 1, rx_count); fifo_status(); break;
    case AK_NE_CLOCK_WAIT:
        if (clock_progress) {
            OSCCTRLbits.PLL1RDY = 1u;
            PLL1CONbits.DIVSWEN = PLL1CONbits.OSWEN = 0u;
            PLL1CONbits.FOUTSWEN = PLL1CONbits.PLLSWEN = 0u;
            PLL1CONbits.CLKRDY = 1u;
            CLK6CONbits.DIVSWEN = CLK6CONbits.OSWEN = 0u;
            CLK6CONbits.CLKRDY = 1u;
        }
        break;
    case AK_NE_ADC_POWER: if (adc_progress) AD1CONbits.ADRDY = 1u; break;
    case AK_NE_ADC_TRIGGER:
        if (adc_progress) { AD1CH0DATA = 0xabcdu; AD1STATbits.CH0RDY = 1u; }
        break;
    default: assert(0);
    }
}
static mcu_hal_tick_t other_clock(void) { return 777u; }
static ak_normal_extender_board_t board(void)
{
    /* Arbitrary HOST FIXTURE assignments, never a deployable board profile. */
    ak_normal_extender_board_t b = {0};
    b.reviewed = true; b.ss_rp = 52u; b.sck_rp = 50u; b.sdi_rp = 51u;
    b.sdo_rp = 49u; b.ready_rp = 53u; b.gpio_rp = 54u; b.pwm_rp = 55u;
    b.profile.capabilities = PE_CAP_GPIO | PE_CAP_PWM | PE_CAP_ADC;
    b.profile.lease_ticks = 1000000u;
    b.profile.gpio_pin = AK_NORMAL_EXTENDER_GPIO_TOKEN;
    b.profile.gpio_config.direction = MCU_HAL_GPIO_OUTPUT;
    b.profile.gpio_config.drive = MCU_HAL_GPIO_PUSH_PULL;
    b.profile.pwm_config.frequency_hz = 1000u;
    b.profile.pwm_config.timeout_ticks = 10000u;
    b.profile.adc_full_scale = 4095u;
    b.profile.adc_config.reference = MCU_HAL_ADC_REF_VDD;
    b.profile.adc_config.reference_uv = 3300000u;
    b.profile.adc_config.timeout_ticks = 10000u;
    return b;
}
static void reset(void)
{
    ak_normal_extender_shutdown(); ak_mock_register_reset();
    tx_count = rx_count = captured_count = hook_count = 0u;
    clock_progress = adc_progress = true; rx_stuck = false; tick_step = 1u;
    CLK1CONbits.COSC = 1u; CLK1CONbits.CLKRDY = 1u;
    PORTD = 8u; SPI1STATbits.SPIRBE = 1u;
}
static void begin(void)
{
    captured_count = 0u; PORTD &= ~8u; ak_normal_extender_poll(&transport);
    assert((LATD & 16u) == 0u);
}
static void exchange(uint8_t byte)
{
    assert(tx_count && rx_count < 8u);
    captured[captured_count++] = tx[0]; --tx_count; memmove(tx, tx + 1, tx_count);
    rx[rx_count++] = byte; fifo_status(); ak_normal_extender_poll(&transport);
}
static void finish(void) { PORTD |= 8u; ak_normal_extender_poll(&transport); }
static void request(uint8_t op, uint32_t seq, uint32_t arg)
{
    uint8_t frame[PE_FRAME_SIZE]; unsigned i;
    pe_make_request(frame, op, 123u, seq, arg);
    begin(); for (i = 0; i < PE_FRAME_SIZE; ++i) exchange(frame[i]); finish();
}
int main(void)
{
    ak_normal_extender_board_t b;
    mcu_hal_pwm_actual_t actual;
    uint16_t raw;
    uint32_t rejected, sequence;
    reset(); b = board(); b.reviewed = false;
    assert(ak_normal_extender_initialize(&b, 123u, &service, &transport) == MCU_HAL_EINVAL);
    assert(!T1CONbits.ON && !SPI1CON1bits.ON && hook_count == 0u);
    { const mcu_hal_time_source_t other = { other_clock, 1u }; mcu_hal_tick_t now;
      assert(mcu_hal_time_bind(&other) == MCU_HAL_OK);
      b = board();
      assert(ak_normal_extender_initialize(&b, 123u, &service, &transport) == MCU_HAL_EBUSY);
      SPI1CON1bits.ON = T1CONbits.ON = 1u;
      ak_normal_extender_shutdown();
      assert(SPI1CON1bits.ON && T1CONbits.ON);
      assert(mcu_hal_time_now(&now) == MCU_HAL_OK && now == 777u);
      mcu_hal_time_unbind(); SPI1CON1bits.ON = T1CONbits.ON = 0u;
    }
    b = board(); b.profile.lease_ticks = 0u;
    assert(ak_normal_extender_initialize(&b, 123u, &service, &transport) == MCU_HAL_EINVAL);
    b = board(); b.profile.gpio_config.direction = (mcu_hal_gpio_dir_t)99;
    assert(ak_normal_extender_initialize(&b, 123u, &service, &transport) == MCU_HAL_EINVAL);
    b = board(); b.profile.pwm_config.timeout_ticks = b.profile.lease_ticks;
    assert(ak_normal_extender_initialize(&b, 123u, &service, &transport) == MCU_HAL_EINVAL);
    b = board(); b.profile.pwm_config.frequency_hz = 2000001u;
    assert(ak_normal_extender_initialize(&b, 123u, &service, &transport) == MCU_HAL_EINVAL);
    b = board(); b.profile.pwm_config.duty_ppm = 1000001u;
    assert(ak_normal_extender_initialize(&b, 123u, &service, &transport) == MCU_HAL_EINVAL);
    b = board(); b.profile.adc_config.timeout_ticks = b.profile.lease_ticks;
    assert(ak_normal_extender_initialize(&b, 123u, &service, &transport) == MCU_HAL_EINVAL);
    b = board(); b.profile.adc_config.reference_uv = 0u;
    assert(ak_normal_extender_initialize(&b, 123u, &service, &transport) == MCU_HAL_EINVAL);
    assert(hook_count == 0u && !T1CONbits.ON && !SPI1CON1bits.ON && LATD == 0u);
    b = board(); b.sck_rp = b.ss_rp;
    assert(ak_normal_extender_initialize(&b, 123u, &service, &transport) == MCU_HAL_EINVAL);
    b = board(); b.sdo_rp = 11u;
    assert(ak_normal_extender_initialize(&b, 123u, &service, &transport) == MCU_HAL_EINVAL);
    b = board(); CLK1DIV = 1u;
    assert(ak_normal_extender_initialize(&b, 123u, &service, &transport) == MCU_HAL_ESTATE);
    reset(); b = board();
    assert(ak_normal_extender_initialize(&b, 123u, &service, &transport) == MCU_HAL_OK);
    assert(mcu_hal_time_resolution_us() == 2u && PR1 == UINT32_MAX && T1CONbits.TCKPS == 1u);
    assert(!SPI1CON1bits.MSTEN && SPI1CON1bits.SSEN && SPI1CON1bits.ENHBUF && SPI1CON1bits.CKE);
    assert(RPINR10bits.SS1R == 52u && RPINR10bits.SCK1R == 50u && RPINR10bits.SDI1R == 51u);
    assert((RPOR12 & 0x7fu) == 13u && (TRISD & 14u) == 14u && (TRISD & 1u) == 0u);
    assert(tx_count == 8u && (LATD & 16u));
    assert(AD1CONbits.ON && AD1CONbits.STNDBY == 0u && AD1CONbits.MODE == 0u);
    assert(PLL1DIVbits.PLLFBDIV == 80u && VCO1DIVbits.INTDIV == 1u && CLK6CONbits.NOSC == 7u);
    assert(ANSELA & 4u);
    request(PE_ARM, 1u, 0u); assert(service.armed);
    assert(captured[0] == 'P' && captured[1] == 'R' && captured[3] == PE_HELLO);
    request(PE_GPIO_WRITE, 2u, 1u); assert(LATD & 32u);
    request(PE_PWM_DUTY, 3u, 500000u); request(PE_PWM_START, 4u, 0u);
    assert(CCP1CON1bits.ON && CCP1CON1bits.MOD == 5u && CCP1PR == 3999u && CCP1RB == 2000u);
    assert(((RPOR13 >> 16) & 0x7fu) == 24u);
    assert(mcu_hal_pwm_set_duty(0u, 0u, 1000000u, &actual) == MCU_HAL_OK);
    assert(!CCP1CON1bits.ON && (LATD & 64u));
    assert(mcu_hal_pwm_stop(0u, 0u) == MCU_HAL_OK && !(LATD & 64u));
    assert(mcu_hal_adc_read_raw(0u, 0u, &raw) == MCU_HAL_OK && raw == 0xbcdu);
    rejected = transport.rejected_frames; sequence = service.applied_sequence;
    begin(); exchange(1u); finish();
    assert(transport.rejected_frames == rejected + 1u && service.applied_sequence == sequence);
    rejected = transport.rejected_frames;
    begin(); SPI1STATbits.SPIROV = 1u; ak_normal_extender_poll(&transport); finish();
    assert(transport.rejected_frames == rejected + 1u && !SPI1STATbits.SPIROV);
    PORTD &= ~8u;
    assert(transport.hw.restart(NULL) == MCU_HAL_ESTATE); PORTD |= 8u;
    TMR1 = UINT32_MAX - 2u;
    { mcu_hal_tick_t a, c; assert(mcu_hal_time_now(&a) == MCU_HAL_OK);
      TMR1 += 5u; assert(mcu_hal_time_now(&c) == MCU_HAL_OK); assert(mcu_hal_elapsed(c,a) == 6u); }
    TMR1 = service.activity + b.profile.lease_ticks;
    ak_normal_extender_poll(&transport); assert(!service.armed && !(LATD & 32u) && !(LATD & 64u));
    AD1STATbits.CH0RDY = 0u; adc_progress = false; tick_step = 100u;
    assert(mcu_hal_adc_read_raw(0u, 0u, &raw) == MCU_HAL_ETIMEOUT);
    assert(!AD1CONbits.ON && !CLK6CONbits.ON && !PLL1CONbits.ON);
    CCP1STATbits.RBWIP = 1u;
    assert(mcu_hal_pwm_start(0u, 0u) == MCU_HAL_ETIMEOUT);
    assert(!CCP1CON1bits.ON && !(LATD & 64u));
    CCP1STATbits.RBWIP = 0u;
    SPI1STATbits.SPITUR = SPI1STATbits.FRMERR = 1u;
    assert(transport.hw.faults(NULL) == 6u);
    rx_stuck = true;
    assert(transport.hw.restart(NULL) == MCU_HAL_ETIMEOUT && !SPI1CON1bits.ON);
    rx_stuck = false;
    reset(); b = board(); adc_progress = false; tick_step = 100u;
    assert(ak_normal_extender_initialize(&b, 123u, &service, &transport) == MCU_HAL_ETIMEOUT);
    assert(!AD1CONbits.ON && !CLK6CONbits.ON && !PLL1CONbits.ON);
    reset(); b = board(); clock_progress = false; tick_step = 100u;
    assert(ak_normal_extender_initialize(&b, 123u, &service, &transport) == MCU_HAL_ETIMEOUT);
    assert(!T1CONbits.ON && !SPI1CON1bits.ON && !(LATD & 16u));
    { unsigned mode;
      for (mode = 0u; mode != 4u; ++mode) {
        reset(); b = board(); b.profile.capabilities = 0u; b.spi_mode = (uint8_t)mode;
        assert(ak_normal_extender_initialize(&b, 123u + mode, &service, &transport) == MCU_HAL_OK);
        assert(SPI1CON1bits.CKP == (mode >= 2u));
        assert(SPI1CON1bits.CKE == ((mode & 1u) == 0u));
        transport.hw.stop(NULL);
        assert(!SPI1CON1bits.ON && (TRISD & 1u) && !(LATD & 16u));
      }
    }
    ak_normal_extender_shutdown();
    puts("AK normal extender exact-register host regression PASS");
    return 0;
}

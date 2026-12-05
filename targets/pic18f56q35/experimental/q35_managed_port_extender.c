#include <xc.h>
#include <stdint.h>

#include "q35_managed_port_extender.h"

/* EV55P36A exact board binding. */
#define Q35_MANAGED_SPI_SDI_PPS UINT8_C(0x08) /* RB0 */
#define Q35_MANAGED_SPI_SCK_PPS UINT8_C(0x0A) /* RB2 */
#define Q35_MANAGED_SPI_SS_PPS UINT8_C(0x07)  /* RA7 */
#define Q35_MANAGED_SPI_SDO_PPS UINT8_C(0x1B) /* SPI1 SDO -> RB1 */
#define Q35_MANAGED_PWM1_PPS UINT8_C(0x0E)    /* PWM1S1P1_OUT -> RF4 */
#define Q35_MANAGED_ADC_RF0 UINT8_C(0x28)     /* RF0/ANF0 */

/* Exact PIC18F26/46/56Q35 DMA start-request selectors. */
#define Q35_MANAGED_DMA_IRQ_SPI1_RX UINT8_C(0x34)
#define Q35_MANAGED_DMA_IRQ_SPI1_TX UINT8_C(0x35)

#define Q35_MANAGED_DMA_RX UINT8_C(0)
#define Q35_MANAGED_DMA_TX UINT8_C(1)
#define Q35_MANAGED_DMA_UNUSED_3 UINT8_C(2)
#define Q35_MANAGED_DMA_UNUSED_4 UINT8_C(3)

#define Q35_MANAGED_DMA_ENABLE_TRIGGER UINT8_C(0xC0)
/* RX: destination increments, stop start requests when 9th byte reloads. */
#define Q35_MANAGED_DMA_RX_CON1 UINT8_C(0x60)
/* TX: source increments, stop start requests after 8 response bytes. */
#define Q35_MANAGED_DMA_TX_CON1 UINT8_C(0x03)

#define Q35_MANAGED_RX_STORAGE_BYTES UINT8_C(9)

/* SPI Mode 0, active-low SS. */
#define Q35_MANAGED_SPI_CON1 UINT8_C(0x44)
/* Full duplex client: TXR=1, RXR=1, SSET=0. */
#define Q35_MANAGED_SPI_CON2 UINT8_C(0x03)
#define Q35_MANAGED_SPI_EOSIE UINT8_C(0x10)

/* ADC: ON=1, ADCRC clock, right-justified. */
#define Q35_MANAGED_ADC_CON0 UINT8_C(0x94)
#define Q35_MANAGED_ADC_TRIGGER_PPS UINT8_C(0x01)

/* PWM software-buffer load; bit7 EN, bit2 LD. */
#define Q35_MANAGED_PWM_ENABLE UINT8_C(0x80)
#define Q35_MANAGED_PWM_LOAD UINT8_C(0x04)
#define Q35_MANAGED_PWM_RF4_MASK UINT8_C(0x10)

/*
 * Timer0: FOSC/4=16 MHz, prescale 1:64 -> 250 kHz.
 * TMR0H=249 gives a 1 ms period; OUTPS=1:10 gives one IRQ every 10 ms.
 */
#define Q35_MANAGED_T0CON1 UINT8_C(0x46)
#define Q35_MANAGED_T0CON0 UINT8_C(0x89)
#define Q35_MANAGED_TMR0H UINT8_C(249)

#define Q35_DMA_SOURCE_ADDRESS(ptr) ((__uint24)(uintptr_t)(ptr))
#define Q35_DMA_DEST_ADDRESS(ptr) ((uint16_t)(uintptr_t)(ptr))

/*
 * RX has one overflow sentinel byte. Exact 8-byte frames leave DMAnDCNT==1.
 * The 9th byte reloads the destination counter, raises DMA1DCNTIF and, because
 * DSTP=1, clears SIRQEN. This makes overlength frames fail closed.
 */
static volatile uint8_t s_rx_dma[Q35_MANAGED_RX_STORAGE_BYTES];
static volatile uint8_t s_tx_dma[Q35_MANAGED_FRAME_BYTES];

static volatile uint8_t s_ack_sequence = UINT8_C(0xFF);
static volatile uint8_t s_applied_gpio;
static volatile uint8_t s_applied_pwm;
static volatile uint8_t s_sticky_status;
static volatile uint8_t s_output_enabled;
static volatile uint8_t s_lease_ticks;
static volatile uint8_t s_adc_valid;
static volatile uint16_t s_adc_shadow;

static uint8_t q35_managed_lock_pps(void)
{
    if (PPSLOCKbits.PPSLOCKED != 0u) {
        return 0u;
    }
    PPSLOCK = UINT8_C(0x55);
    PPSLOCK = UINT8_C(0xAA);
    PPSLOCKbits.PPSLOCKED = 1u;
    return PPSLOCKbits.PPSLOCKED != 0u ? 1u : 0u;
}

static uint8_t q35_managed_lock_arbiter(void)
{
    if (PRLOCKbits.PRLOCKED != 0u) {
        return 0u;
    }
    PRLOCK = UINT8_C(0x55);
    PRLOCK = UINT8_C(0xAA);
    PRLOCKbits.PRLOCKED = 1u;
    return PRLOCKbits.PRLOCKED != 0u ? 1u : 0u;
}

static void q35_managed_disable_dma(void)
{
    DMASELECT = Q35_MANAGED_DMA_RX;
    DMAnCON0 = UINT8_C(0x00);
    DMASELECT = Q35_MANAGED_DMA_TX;
    DMAnCON0 = UINT8_C(0x00);
    DMASELECT = Q35_MANAGED_DMA_UNUSED_3;
    DMAnCON0 = UINT8_C(0x00);
    DMASELECT = Q35_MANAGED_DMA_UNUSED_4;
    DMAnCON0 = UINT8_C(0x00);
}

void q35_managed_port_extender_safe_stop(void)
{
    INTCON0bits.GIE = 0u;
    INTCON0bits.IPEN = 0u;
    PIE6bits.SPI1IE = 0u;
    PIE8bits.TMR0IE = 0u;
    T0CON0 = UINT8_C(0x00);

    SPI1CON0 = UINT8_C(0x00);
    q35_managed_disable_dma();
    PWM1CON = UINT8_C(0x00);
    ADCON0 = UINT8_C(0x00);

    LATD = UINT8_C(0x00);
    TRISD = UINT8_C(0x00);

    LATF &= (uint8_t)~Q35_MANAGED_PWM_RF4_MASK;
    ANSELF |= Q35_MANAGED_PWM_RF4_MASK;
    TRISF |= Q35_MANAGED_PWM_RF4_MASK;

    /* MISO is tri-stated when the managed endpoint is not armed. */
    TRISB |= UINT8_C(0x02);
}

static void q35_managed_configure_pins_pps(void)
{
    ANSELA &= (uint8_t)~UINT8_C(0x80);
    TRISA |= UINT8_C(0x80);

    ANSELB &= (uint8_t)~UINT8_C(0x07);
    TRISB |= UINT8_C(0x07);

    LATD = UINT8_C(0x00);
    TRISD = UINT8_C(0x00);

    /* RF4 is configured digital but remains high-Z until OUTPUT_ENABLE. */
    ANSELF &= (uint8_t)~Q35_MANAGED_PWM_RF4_MASK;
    TRISF |= Q35_MANAGED_PWM_RF4_MASK;
    ANSELF |= UINT8_C(0x01);
    TRISF |= UINT8_C(0x01);

    SPI1SDIPPS = Q35_MANAGED_SPI_SDI_PPS;
    SPI1SCKPPS = Q35_MANAGED_SPI_SCK_PPS;
    SPI1SSPPS = Q35_MANAGED_SPI_SS_PPS;
    RB1PPS = Q35_MANAGED_SPI_SDO_PPS;
    ADACTPPS = Q35_MANAGED_SPI_SS_PPS;
    RF4PPS = Q35_MANAGED_PWM1_PPS;
}

static void q35_managed_configure_pwm(void)
{
    PWM1CON = UINT8_C(0x00);
    PWM1ERS = UINT8_C(0x00);
    PWM1CLK = UINT8_C(0x02);
    PWM1LDS = UINT8_C(0x00); /* software LD after validated PWM changes */
    PWM1PRL = UINT8_C(0x00);
    PWM1PRH = UINT8_C(0xFF);
    PWM1CPRE = UINT8_C(0x00);
    PWM1PIPOS = UINT8_C(0x00);
    PWM1GIR = UINT8_C(0x00);
    PWM1GIE = UINT8_C(0x00);
    PWM1S1CFG = UINT8_C(0x00);
    PWM1S1P1L = UINT8_C(0x00);
    PWM1S1P1H = UINT8_C(0x00);
    PWM1S1P2L = UINT8_C(0x00);
    PWM1S1P2H = UINT8_C(0x00);
    /* Keep PWM disabled until the first accepted OUTPUT_ENABLE command. */
}

static void q35_managed_configure_adc(void)
{
    ADCON0 = UINT8_C(0x00);
    ADREF = UINT8_C(0x00);
    ADPCH = Q35_MANAGED_ADC_RF0;
    ADACT = Q35_MANAGED_ADC_TRIGGER_PPS;
    PIR1bits.ADIF = 0u;
    ADCON0 = Q35_MANAGED_ADC_CON0;
}

static void q35_managed_configure_spi_disabled(void)
{
    SPI1CON0 = UINT8_C(0x00);
    SPI1CON1 = Q35_MANAGED_SPI_CON1;
    SPI1CON2 = Q35_MANAGED_SPI_CON2;
    SPI1TWIDTH = UINT8_C(0x00);
    SPI1TCNTH = UINT8_C(0x00);
    SPI1TCNTL = UINT8_C(0x00);
    SPI1INTE = Q35_MANAGED_SPI_EOSIE;
    SPI1INTF = UINT8_C(0x00);
    SPI1STATUSbits.CLRBF = 1u;
}

static void q35_managed_configure_dma(void)
{
    DMASELECT = Q35_MANAGED_DMA_RX;
    DMAnCON0 = UINT8_C(0x00);
    DMAnCON1 = Q35_MANAGED_DMA_RX_CON1;
    DMAnSSA = Q35_DMA_SOURCE_ADDRESS(&SPI1RXB);
    DMAnSSZH = UINT8_C(0x00);
    DMAnSSZL = UINT8_C(0x01);
    DMAnDSA = Q35_DMA_DEST_ADDRESS(&s_rx_dma[0]);
    DMAnDSZH = UINT8_C(0x00);
    DMAnDSZL = Q35_MANAGED_RX_STORAGE_BYTES;
    DMAnSIRQ = Q35_MANAGED_DMA_IRQ_SPI1_RX;
    DMAnAIRQ = UINT8_C(0x00);

    DMASELECT = Q35_MANAGED_DMA_TX;
    DMAnCON0 = UINT8_C(0x00);
    DMAnCON1 = Q35_MANAGED_DMA_TX_CON1;
    DMAnSSA = Q35_DMA_SOURCE_ADDRESS(&s_tx_dma[0]);
    DMAnSSZH = UINT8_C(0x00);
    DMAnSSZL = Q35_MANAGED_FRAME_BYTES;
    DMAnDSA = Q35_DMA_DEST_ADDRESS(&SPI1TXB);
    DMAnDSZH = UINT8_C(0x00);
    DMAnDSZL = UINT8_C(0x01);
    DMAnSIRQ = Q35_MANAGED_DMA_IRQ_SPI1_TX;
    DMAnAIRQ = UINT8_C(0x00);
}

static void q35_managed_clear_dma_flags(void)
{
    PIR3bits.DMA1SCNTIF = 0u;
    PIR3bits.DMA1DCNTIF = 0u;
    PIR3bits.DMA1ORIF = 0u;
    PIR3bits.DMA1AIF = 0u;
    PIR3bits.DMA2SCNTIF = 0u;
    PIR3bits.DMA2DCNTIF = 0u;
    PIR3bits.DMA2ORIF = 0u;
    PIR3bits.DMA2AIF = 0u;
}

static void q35_managed_configure_priorities(void)
{
    DMA1PR = UINT8_C(0x00);
    DMA2PR = UINT8_C(0x01);
    ISRPR = UINT8_C(0x02);
    MAINPR = UINT8_C(0x03);
    DMA3PR = UINT8_C(0x06);
    DMA4PR = UINT8_C(0x07);
}

static void q35_managed_configure_timer0(void)
{
    T0CON0 = UINT8_C(0x00);
    T0CON1 = Q35_MANAGED_T0CON1;
    TMR0H = Q35_MANAGED_TMR0H;
    TMR0L = UINT8_C(0x00);
    PIR8bits.TMR0IF = 0u;
    T0CON0 = Q35_MANAGED_T0CON0;
}

static uint8_t q35_managed_dynamic_status(void)
{
    uint8_t status = s_sticky_status;

    if (s_output_enabled != 0u) {
        status |= Q35_MANAGED_STATUS_OUTPUT_ENABLED;
    }
    if (s_lease_ticks != 0u) {
        status |= Q35_MANAGED_STATUS_LEASE_ACTIVE;
    }
    if (s_adc_valid != 0u) {
        status |= Q35_MANAGED_STATUS_ADC_VALID;
    }
    if (s_output_enabled != 0u && PWM1CONbits.LD != 0u) {
        status |= Q35_MANAGED_STATUS_PWM_BUSY;
    }
    return status;
}

static void q35_managed_build_next_response(void)
{
    q35_managed_response_state_t state;
    uint8_t i;
    uint8_t frame[Q35_MANAGED_FRAME_BYTES];

    state.ack_sequence = s_ack_sequence;
    state.status = q35_managed_dynamic_status();
    state.applied_gpio = s_applied_gpio;
    state.applied_pwm = s_applied_pwm;
    state.portd_sample = PORTD;
    state.adc_result = s_adc_shadow;

    q35_managed_build_response(&state, frame);
    for (i = 0u; i < Q35_MANAGED_FRAME_BYTES; ++i) {
        s_tx_dma[i] = frame[i];
    }
}

static void q35_managed_disable_outputs(void)
{
    /* Disable PWM first; RF4 then becomes high-Z. GPIO safe state is low. */
    PWM1CON = UINT8_C(0x00);
    LATF &= (uint8_t)~Q35_MANAGED_PWM_RF4_MASK;
    TRISF |= Q35_MANAGED_PWM_RF4_MASK;
    LATD = UINT8_C(0x00);

    PWM1S1P1L = UINT8_C(0x00);
    PWM1S1P1H = UINT8_C(0x00);
    s_applied_gpio = UINT8_C(0x00);
    s_applied_pwm = UINT8_C(0x00);
    s_output_enabled = 0u;
    s_lease_ticks = 0u;
}

static uint8_t q35_managed_try_apply_enabled_image(uint8_t gpio, uint8_t pwm)
{
    if (s_output_enabled == 0u) {
        /* Enabling a disabled PWM copies the programmed parameters to buffers. */
        PWM1CON = UINT8_C(0x00);
        PWM1S1P1L = UINT8_C(0x00);
        PWM1S1P1H = pwm;
        PWM1CON = Q35_MANAGED_PWM_ENABLE;
        TRISF &= (uint8_t)~Q35_MANAGED_PWM_RF4_MASK;
        LATD = gpio;

        s_applied_gpio = gpio;
        s_applied_pwm = pwm;
        s_output_enabled = 1u;
        s_lease_ticks = Q35_MANAGED_LEASE_TICKS;
        return 1u;
    }

    if (pwm != s_applied_pwm) {
        /*
         * DS40002671A: after LD is set, parameter registers must not be changed
         * until hardware clears LD. Reject this process image while busy; the
         * host sees unchanged ACK plus PWM_BUSY and can retry unchanged data.
         */
        if (PWM1CONbits.LD != 0u) {
            return 0u;
        }
        PWM1S1P1L = UINT8_C(0x00);
        PWM1S1P1H = pwm;
        PWM1CON |= Q35_MANAGED_PWM_LOAD;
        s_applied_pwm = pwm;
    }

    /* GPIO-only updates are not rate-limited when the PWM image is unchanged. */
    LATD = gpio;
    s_applied_gpio = gpio;
    s_lease_ticks = Q35_MANAGED_LEASE_TICKS;
    return 1u;
}

static void q35_managed_rearm_spi(void)
{
    SPI1CON0 = UINT8_C(0x00);

    DMASELECT = Q35_MANAGED_DMA_RX;
    DMAnCON0 = UINT8_C(0x00);
    DMASELECT = Q35_MANAGED_DMA_TX;
    DMAnCON0 = UINT8_C(0x00);

    q35_managed_clear_dma_flags();
    SPI1STATUSbits.CLRBF = 1u;
    SPI1INTF = UINT8_C(0x00);

    /* TX first so response data can fill the FIFO before the next SS edge. */
    DMASELECT = Q35_MANAGED_DMA_TX;
    DMAnCON0 = Q35_MANAGED_DMA_ENABLE_TRIGGER;
    DMASELECT = Q35_MANAGED_DMA_RX;
    DMAnCON0 = Q35_MANAGED_DMA_ENABLE_TRIGGER;

    SPI1CON0 = UINT8_C(0x80);
}

static void q35_managed_capture_adc(void)
{
    if (PIR1bits.ADIF != 0u) {
        s_adc_shadow = (uint16_t)(ADRES & UINT16_C(0x03FF));
        s_adc_valid = 1u;
        PIR1bits.ADIF = 0u;
    }
}

static uint8_t q35_managed_try_accept_command(
    const uint8_t command[Q35_MANAGED_FRAME_BYTES])
{
    uint8_t flags = command[Q35_MANAGED_CMD_FLAGS];
    uint8_t accepted;

    if ((flags & Q35_MANAGED_FLAG_OUTPUT_ENABLE) != 0u) {
        accepted = q35_managed_try_apply_enabled_image(
            command[Q35_MANAGED_CMD_GPIO],
            command[Q35_MANAGED_CMD_PWM]);
        if (accepted == 0u) {
            return 0u;
        }
    } else {
        q35_managed_disable_outputs();
    }

    if ((flags & Q35_MANAGED_FLAG_CLEAR_STICKY) != 0u) {
        s_sticky_status = 0u;
    }
    s_ack_sequence = command[Q35_MANAGED_CMD_SEQUENCE];
    return 1u;
}

static void q35_managed_service_eos(void)
{
    uint8_t spi_flags = SPI1INTF;
    uint8_t ss_fault = (uint8_t)(SPI1CON2 & UINT8_C(0x40));
    uint16_t rx_remaining;
    uint8_t rx_reloaded;
    uint8_t exact_length;
    uint8_t i;
    uint8_t command[Q35_MANAGED_FRAME_BYTES];
    q35_managed_command_result_t result;

    /* SS is inactive. Recycle framing from byte zero after every transaction. */
    SPI1CON0 = UINT8_C(0x00);

    DMASELECT = Q35_MANAGED_DMA_RX;
    rx_remaining = (uint16_t)DMAnDCNT;
    rx_reloaded = PIR3bits.DMA1DCNTIF != 0u ? 1u : 0u;

    q35_managed_capture_adc();

    exact_length =
        (rx_remaining == UINT16_C(1)) &&
        (rx_reloaded == 0u) &&
        ((spi_flags & UINT8_C(0x04)) == 0u) &&
        (ss_fault == 0u);

    if ((spi_flags & UINT8_C(0x02)) != 0u) {
        /* MISO underflow does not alter MOSI, but is a sticky comm diagnostic. */
        s_sticky_status |= Q35_MANAGED_STATUS_COMM_ERROR;
    }

    if (exact_length == 0u) {
        s_sticky_status |= Q35_MANAGED_STATUS_COMM_ERROR;
    } else {
        /* Stable, non-volatile process-image snapshot after SPI has stopped. */
        for (i = 0u; i < Q35_MANAGED_FRAME_BYTES; ++i) {
            command[i] = s_rx_dma[i];
        }

        result = q35_managed_validate_command(command);
        if (result == Q35_MANAGED_COMMAND_VALID) {
            (void)q35_managed_try_accept_command(command);
        } else {
            s_sticky_status |= Q35_MANAGED_STATUS_COMM_ERROR;
        }
    }

    q35_managed_build_next_response();
    q35_managed_rearm_spi();
}

static void q35_managed_service_lease_tick(void)
{
    if (s_lease_ticks != 0u) {
        --s_lease_ticks;
        if (s_lease_ticks == 0u && s_output_enabled != 0u) {
            q35_managed_disable_outputs();
            s_sticky_status |= Q35_MANAGED_STATUS_LEASE_EXPIRED;
        }
    }
}

void __interrupt() q35_managed_port_extender_isr(void)
{
    /* Timer first: a valid EOS command in the same interrupt reloads full lease. */
    if (PIR8bits.TMR0IF != 0u) {
        PIR8bits.TMR0IF = 0u;
        q35_managed_service_lease_tick();
    }

    if (SPI1INTFbits.EOSIF != 0u) {
        q35_managed_service_eos();
    }
}

uint8_t q35_managed_port_extender_initialize(void)
{
    uint8_t i;

    q35_managed_port_extender_safe_stop();

    if (PPSLOCKbits.PPSLOCKED != 0u ||
        PRLOCKbits.PRLOCKED != 0u) {
        return 0u;
    }

    for (i = 0u; i < Q35_MANAGED_RX_STORAGE_BYTES; ++i) {
        s_rx_dma[i] = 0u;
    }
    for (i = 0u; i < Q35_MANAGED_FRAME_BYTES; ++i) {
        s_tx_dma[i] = 0u;
    }

    s_ack_sequence = UINT8_C(0xFF);
    s_applied_gpio = 0u;
    s_applied_pwm = 0u;
    s_sticky_status = 0u;
    s_output_enabled = 0u;
    s_lease_ticks = 0u;
    s_adc_valid = 0u;
    s_adc_shadow = 0u;

    q35_managed_configure_pins_pps();
    if (q35_managed_lock_pps() == 0u) {
        q35_managed_port_extender_safe_stop();
        return 0u;
    }

    q35_managed_configure_pwm();
    q35_managed_configure_adc();
    q35_managed_configure_spi_disabled();
    q35_managed_configure_dma();
    q35_managed_clear_dma_flags();
    q35_managed_configure_priorities();

    if (q35_managed_lock_arbiter() == 0u) {
        q35_managed_port_extender_safe_stop();
        return 0u;
    }

    q35_managed_configure_timer0();
    q35_managed_build_next_response();
    q35_managed_rearm_spi();

    /* MVECEN=0 image: keep interrupt priorities disabled; all enabled IRQs use one ISR. */
    INTCON0bits.IPEN = 0u;
    PIE6bits.SPI1IE = 1u;
    PIE8bits.TMR0IE = 1u;
    INTCON0bits.GIE = 1u;
    return 1u;
}

void q35_managed_port_extender_idle_forever(void)
{
    CPUDOZE |= UINT8_C(0x80);
    for (;;) {
        SLEEP();
    }
}

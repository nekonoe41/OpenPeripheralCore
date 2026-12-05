#include <xc.h>
#include <stdint.h>
#include "q35_hw_endpoint.h"

/*
 * EV55P36A exact board binding:
 *   SPI1 SDI = RB0, SDO = RB1 (unused), SCK = RB2, SS = RA7
 *   PWM1 S1P1 = RF4
 *   ADC input = RF0/ANF0
 *   GPIO output bank = RD7:RD0
 *
 * PPS input encoding is PORT-index*8 + pin:
 *   RA7=0x07, RB0=0x08, RB2=0x0A.
 */
#define Q35_CNANO_SPI_SDI_PPS UINT8_C(0x08)
#define Q35_CNANO_SPI_SCK_PPS UINT8_C(0x0A)
#define Q35_CNANO_SPI_SS_PPS  UINT8_C(0x07)
#define Q35_CNANO_PWM1_PPS    UINT8_C(0x0E) /* PWM1S1P1_OUT */
#define Q35_CNANO_ADC_RF0      UINT8_C(0x28) /* RF0/ANF0 */

/* Exact PIC18F26/46/56Q35 DMA start-request selectors (DS40002671A). */
#define Q35_DMA_IRQ_DMA1_DCNT UINT8_C(0x19)
#define Q35_DMA_IRQ_SPI1_RX   UINT8_C(0x34)

#define Q35_DMA_CHANNEL_1 UINT8_C(0)
#define Q35_DMA_CHANNEL_2 UINT8_C(1)
#define Q35_DMA_CHANNEL_3 UINT8_C(2)
#define Q35_DMA_CHANNEL_4 UINT8_C(3)

/* DMAnCON0: EN | SIRQEN. */
#define Q35_DMA_ENABLE_TRIGGER UINT8_C(0xC0)
/* DMAnCON1: destination increments; source fixed; SFR/GPR; continuous. */
#define Q35_DMA_DST_INCREMENT UINT8_C(0x40)
#define Q35_DMA_FIXED_FIXED   UINT8_C(0x00)

/* SPI1CON1: CKE=1, CKP=0, SSP=1 => mode 0, active-low SS. */
#define Q35_SPI_CLIENT_CON1 UINT8_C(0x44)
/* SPI1CON2: RXR=1, TXR=0, SSET=0 => RX-only, SS-gated client. */
#define Q35_SPI_CLIENT_CON2 UINT8_C(0x01)

/* ADCON0: ON=1, CS=ADCRC=1, FM=right justified=1. */
#define Q35_ADC_CON0 UINT8_C(0x94)
/* ADACT=1 selects the input routed through ADACTPPS. */
#define Q35_ADC_TRIGGER_PPS UINT8_C(0x01)

/*
 * DS40002671A PWMxLDS[3:0]:
 *   0x0B = DMA1_Destination_Count_Done
 *   0x0C = DMA2_Destination_Count_Done
 *   0x0D = ZCD1_OUT
 *   0x0E = Reserved
 * DMA2 is therefore the PWM-duty consumer so its completion can request the
 * buffered PWM load directly without spending DMA4.
 */
#define Q35_PWM_AUTOLOAD_DMA2_DCNT UINT8_C(0x0C)

#define Q35_DMA_SOURCE_ADDRESS(ptr) ((__uint24)(uintptr_t)(ptr))
#define Q35_DMA_DEST_ADDRESS(ptr)   ((uint16_t)(uintptr_t)(ptr))

static volatile uint8_t s_rx_frame[Q35_HW_ENDPOINT_FRAME_BYTES];

static uint8_t q35_lock_pps(void)
{
    if (PPSLOCKbits.PPSLOCKED != 0u) {
        return 0u;
    }

    PPSLOCK = UINT8_C(0x55);
    PPSLOCK = UINT8_C(0xAA);
    PPSLOCKbits.PPSLOCKED = 1u;
    return PPSLOCKbits.PPSLOCKED != 0u ? 1u : 0u;
}

static uint8_t q35_lock_arbiter(void)
{
    if (PRLOCKbits.PRLOCKED != 0u) {
        return 0u;
    }

    PRLOCK = UINT8_C(0x55);
    PRLOCK = UINT8_C(0xAA);
    PRLOCKbits.PRLOCKED = 1u;
    return PRLOCKbits.PRLOCKED != 0u ? 1u : 0u;
}

static void q35_configure_arbiter_priorities(void)
{
    /* PIC18 system-arbiter priority 0 is highest and 7 is lowest. */
    DMA1PR = UINT8_C(0x00); /* SPI drain */
    DMA2PR = UINT8_C(0x01); /* PWM duty; completion requests PWM load */
    DMA3PR = UINT8_C(0x02); /* GPIO commit */
    DMA4PR = UINT8_C(0x07); /* unused by implementation v2.3 */
    MAINPR = UINT8_C(0x07);
    ISRPR = UINT8_C(0x07);
}

static void q35_configure_pins_and_pps(void)
{
    /* Digital SPI client inputs. SDO/RB1 is intentionally unused. */
    ANSELA &= (uint8_t)~UINT8_C(0x80);
    TRISA |= UINT8_C(0x80);

    ANSELB &= (uint8_t)~UINT8_C(0x05);
    TRISB |= UINT8_C(0x05);

    /* Dedicated eight-bit hardware output bank, safe-low before direction. */
    LATD = UINT8_C(0x00);
    TRISD = UINT8_C(0x00);

    /* RF4 is PWM output; RF0 remains analog input. */
    ANSELF &= (uint8_t)~UINT8_C(0x10);
    TRISF &= (uint8_t)~UINT8_C(0x10);
    ANSELF |= UINT8_C(0x01);
    TRISF |= UINT8_C(0x01);

    SPI1SDIPPS = Q35_CNANO_SPI_SDI_PPS;
    SPI1SCKPPS = Q35_CNANO_SPI_SCK_PPS;
    SPI1SSPPS = Q35_CNANO_SPI_SS_PPS;
    ADACTPPS = Q35_CNANO_SPI_SS_PPS;
    RF4PPS = Q35_CNANO_PWM1_PPS;
}

static void q35_configure_pwm(void)
{
    PWM1CON = UINT8_C(0x00);
    PWM1ERS = UINT8_C(0x00);
    PWM1CLK = UINT8_C(0x02);    /* FOSC */
    PWM1LDS = Q35_PWM_AUTOLOAD_DMA2_DCNT;
    PWM1PRL = UINT8_C(0x00);
    PWM1PRH = UINT8_C(0xFF);    /* 0xFF00 clocks, about 980 Hz at 64 MHz */
    PWM1CPRE = UINT8_C(0x00);   /* divide by 1 */
    PWM1PIPOS = UINT8_C(0x00);
    PWM1GIR = UINT8_C(0x00);
    PWM1GIE = UINT8_C(0x00);
    PWM1S1CFG = UINT8_C(0x00);  /* left aligned */
    PWM1S1P1L = UINT8_C(0x00);
    PWM1S1P1H = UINT8_C(0x00);
    PWM1S1P2L = UINT8_C(0x00);
    PWM1S1P2H = UINT8_C(0x00);
    PWM1CON = UINT8_C(0x80);    /* enable; initial duty is zero */
}

static void q35_configure_adc(void)
{
    ADCON0 = UINT8_C(0x00);
    ADREF = UINT8_C(0x00);      /* VDD / VSS */
    ADPCH = Q35_CNANO_ADC_RF0;
    ADACT = Q35_ADC_TRIGGER_PPS;
    ADCON0 = Q35_ADC_CON0;
}

static void q35_configure_spi_client_disabled(void)
{
    SPI1CON0 = UINT8_C(0x00);
    SPI1CON1 = Q35_SPI_CLIENT_CON1;
    SPI1CON2 = Q35_SPI_CLIENT_CON2;
    SPI1TWIDTH = UINT8_C(0x00); /* 8-bit transfer width */
    SPI1TCNTH = UINT8_C(0x00);
    SPI1TCNTL = UINT8_C(0x00);
    SPI1INTE = UINT8_C(0x00);
    SPI1INTF = UINT8_C(0x00);
    SPI1STATUSbits.CLRBF = 1u;
}

static void q35_dma1_spi_to_mailbox(void)
{
    DMASELECT = Q35_DMA_CHANNEL_1;
    DMAnCON0 = UINT8_C(0x00);
    DMAnCON1 = Q35_DMA_DST_INCREMENT;
    DMAnSSA = Q35_DMA_SOURCE_ADDRESS(&SPI1RXB);
    DMAnSSZH = UINT8_C(0x00);
    DMAnSSZL = UINT8_C(0x01);
    DMAnDSA = Q35_DMA_DEST_ADDRESS(&s_rx_frame[0]);
    DMAnDSZH = UINT8_C(0x00);
    DMAnDSZL = Q35_HW_ENDPOINT_FRAME_BYTES;
    DMAnSIRQ = Q35_DMA_IRQ_SPI1_RX;
    DMAnAIRQ = UINT8_C(0x00);
}

static void q35_dma2_commit_pwm_duty(void)
{
    DMASELECT = Q35_DMA_CHANNEL_2;
    DMAnCON0 = UINT8_C(0x00);
    DMAnCON1 = Q35_DMA_FIXED_FIXED;
    DMAnSSA = Q35_DMA_SOURCE_ADDRESS(
        &s_rx_frame[Q35_HW_ENDPOINT_FRAME_PWM_DUTY]);
    DMAnSSZH = UINT8_C(0x00);
    DMAnSSZL = UINT8_C(0x01);
    DMAnDSA = Q35_DMA_DEST_ADDRESS(&PWM1S1P1H);
    DMAnDSZH = UINT8_C(0x00);
    DMAnDSZL = UINT8_C(0x01);
    DMAnSIRQ = Q35_DMA_IRQ_DMA1_DCNT;
    DMAnAIRQ = UINT8_C(0x00);
}

static void q35_dma3_commit_gpio(void)
{
    DMASELECT = Q35_DMA_CHANNEL_3;
    DMAnCON0 = UINT8_C(0x00);
    DMAnCON1 = Q35_DMA_FIXED_FIXED;
    DMAnSSA = Q35_DMA_SOURCE_ADDRESS(
        &s_rx_frame[Q35_HW_ENDPOINT_FRAME_GPIO]);
    DMAnSSZH = UINT8_C(0x00);
    DMAnSSZL = UINT8_C(0x01);
    DMAnDSA = Q35_DMA_DEST_ADDRESS(&LATD);
    DMAnDSZH = UINT8_C(0x00);
    DMAnDSZL = UINT8_C(0x01);
    DMAnSIRQ = Q35_DMA_IRQ_DMA1_DCNT;
    DMAnAIRQ = UINT8_C(0x00);
}

static void q35_clear_dma_flags(void)
{
    PIR3bits.DMA1SCNTIF = 0u;
    PIR3bits.DMA1DCNTIF = 0u;
    PIR3bits.DMA1ORIF = 0u;
    PIR3bits.DMA1AIF = 0u;
    PIR3bits.DMA2SCNTIF = 0u;
    PIR3bits.DMA2DCNTIF = 0u;
    PIR3bits.DMA2ORIF = 0u;
    PIR3bits.DMA2AIF = 0u;
    PIR4bits.DMA3SCNTIF = 0u;
    PIR4bits.DMA3DCNTIF = 0u;
    PIR4bits.DMA3ORIF = 0u;
    PIR4bits.DMA3AIF = 0u;
    PIR4bits.DMA4SCNTIF = 0u;
    PIR4bits.DMA4DCNTIF = 0u;
    PIR4bits.DMA4ORIF = 0u;
    PIR4bits.DMA4AIF = 0u;
}

static void q35_disable_dma_channels(void)
{
    DMASELECT = Q35_DMA_CHANNEL_1;
    DMAnCON0 = UINT8_C(0x00);
    DMASELECT = Q35_DMA_CHANNEL_2;
    DMAnCON0 = UINT8_C(0x00);
    DMASELECT = Q35_DMA_CHANNEL_3;
    DMAnCON0 = UINT8_C(0x00);
    DMASELECT = Q35_DMA_CHANNEL_4;
    DMAnCON0 = UINT8_C(0x00);
}

static void q35_enable_dma_channels(void)
{
    /* Arm both frame consumers before the SPI producer. */
    DMASELECT = Q35_DMA_CHANNEL_3;
    DMAnCON0 = Q35_DMA_ENABLE_TRIGGER;
    DMASELECT = Q35_DMA_CHANNEL_2;
    DMAnCON0 = Q35_DMA_ENABLE_TRIGGER;
    DMASELECT = Q35_DMA_CHANNEL_1;
    DMAnCON0 = Q35_DMA_ENABLE_TRIGGER;
}

static void q35_enable_spi_client(void)
{
    SPI1STATUSbits.CLRBF = 1u;
    SPI1CON0 = UINT8_C(0x80);   /* EN=1; MST remains 0 => client */
}

void q35_hw_endpoint_safe_stop(void)
{
    /*
     * Stop the producer first, then every DMA channel. Keep the GPIO bank
     * deterministic low and leave the PWM pin high-impedance. No failure path
     * is allowed to encode diagnostics onto application-facing output pins.
     */
    INTCON0bits.GIE = 0u;
    SPI1CON0 = UINT8_C(0x00);
    q35_disable_dma_channels();
    PWM1CON = UINT8_C(0x00);
    ADCON0 = UINT8_C(0x00);

    LATD = UINT8_C(0x00);
    TRISD = UINT8_C(0x00);

    LATF &= (uint8_t)~UINT8_C(0x10);
    ANSELF |= UINT8_C(0x10);
    TRISF |= UINT8_C(0x10);
}

uint8_t q35_hw_endpoint_initialize(void)
{
    uint8_t i;

    /* Establish a safe terminal state before inspecting protected topology. */
    q35_hw_endpoint_safe_stop();

    if (PPSLOCKbits.PPSLOCKED != 0u ||
        PRLOCKbits.PRLOCKED != 0u) {
        return 0u;
    }

    for (i = 0u; i < Q35_HW_ENDPOINT_FRAME_BYTES; ++i) {
        s_rx_frame[i] = 0u;
    }

    q35_configure_pins_and_pps();
    if (q35_lock_pps() == 0u) {
        q35_hw_endpoint_safe_stop();
        return 0u;
    }

    q35_configure_pwm();
    q35_configure_adc();
    q35_configure_spi_client_disabled();

    /* Configure every used DMA with EN=0 before locking system priorities. */
    q35_dma1_spi_to_mailbox();
    q35_dma2_commit_pwm_duty();
    q35_dma3_commit_gpio();
    q35_clear_dma_flags();
    q35_configure_arbiter_priorities();

    if (q35_lock_arbiter() == 0u) {
        q35_hw_endpoint_safe_stop();
        return 0u;
    }

    q35_enable_dma_channels();
    q35_enable_spi_client();
    return 1u;
}

const volatile uint8_t *q35_hw_endpoint_rx_mailbox(void)
{
    return s_rx_frame;
}

void q35_hw_endpoint_idle_forever(void)
{
    CPUDOZE |= UINT8_C(0x80); /* IDLEN=1: SLEEP instruction enters Idle. */
    for (;;) {
        SLEEP();
    }
}

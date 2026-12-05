#include <xc.h>
#include <stdint.h>

#include "q35_true_cpu_less_r3_boundary.h"

#if defined(Q35_TRUE_CPU_LESS_R3_HAVE_GENERATED_CLB)
#include "generated/q35_true_cpu_less_r3_clb.h"
#endif

#define Q35_R3_DMA_CHANNEL_1 UINT8_C(0)
#define Q35_R3_DMA_CHANNEL_2 UINT8_C(1)
#define Q35_R3_DMA_CHANNEL_3 UINT8_C(2)
#define Q35_R3_DMA_CHANNEL_4 UINT8_C(3)
#define Q35_R3_PWM_RF4_MASK UINT8_C(0x10)
#define Q35_R3_MISO_RB1_MASK UINT8_C(0x02)

static void q35_true_cpu_less_r3_disable_dma(void)
{
    DMASELECT = Q35_R3_DMA_CHANNEL_1;
    DMAnCON0 = UINT8_C(0x00);
    DMASELECT = Q35_R3_DMA_CHANNEL_2;
    DMAnCON0 = UINT8_C(0x00);
    DMASELECT = Q35_R3_DMA_CHANNEL_3;
    DMAnCON0 = UINT8_C(0x00);
    DMASELECT = Q35_R3_DMA_CHANNEL_4;
    DMAnCON0 = UINT8_C(0x00);
}

void q35_true_cpu_less_r3_safe_stop(void)
{
    /* Runtime interrupts are forbidden, including in terminal safe state. */
    INTCON0bits.GIE = 0u;
    INTCON0bits.IPEN = 0u;

#if defined(Q35_TRUE_CPU_LESS_R3_HAVE_GENERATED_CLB)
    q35_true_cpu_less_r3_generated_safe_stop();
#endif

    SPI1CON0 = UINT8_C(0x00);
    q35_true_cpu_less_r3_disable_dma();
    PWM1CON = UINT8_C(0x00);
    ADCON0 = UINT8_C(0x00);
    T0CON0 = UINT8_C(0x00);

    LATD = UINT8_C(0x00);
    TRISD = UINT8_C(0x00);

    LATF &= (uint8_t)~Q35_R3_PWM_RF4_MASK;
    ANSELF |= Q35_R3_PWM_RF4_MASK;
    TRISF |= Q35_R3_PWM_RF4_MASK;

    ANSELB &= (uint8_t)~Q35_R3_MISO_RB1_MASK;
    TRISB |= Q35_R3_MISO_RB1_MASK;
}

uint8_t q35_true_cpu_less_r3_initialize(void)
{
    q35_true_cpu_less_r3_safe_stop();

    if (PPSLOCKbits.PPSLOCKED != 0u || PRLOCKbits.PRLOCKED != 0u) {
        return 0u;
    }

#if defined(Q35_TRUE_CPU_LESS_R3_HAVE_GENERATED_CLB)
    if (q35_true_cpu_less_r3_generated_initialize() == 0u) {
        q35_true_cpu_less_r3_safe_stop();
        return 0u;
    }

    /* Generated initialization is invalid if it enables CPU interrupts. */
    if (INTCON0bits.GIE != 0u || INTCON0bits.IPEN != 0u) {
        q35_true_cpu_less_r3_safe_stop();
        return 0u;
    }
    return 1u;
#else
    /* Architecture-only builds are intentionally non-deployable. */
    return 0u;
#endif
}

void q35_true_cpu_less_r3_idle_forever(void)
{
    CPUDOZE |= UINT8_C(0x80);
q35_true_cpu_less_r3_idle:
    SLEEP();
    goto q35_true_cpu_less_r3_idle;
}

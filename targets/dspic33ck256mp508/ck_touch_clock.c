#include <xc.h>
#include "ck_touch_clock.h"

/* DS70005349J 9.1, figures 9-2/9-3: FRC8 * 64 / (4*2) = FPLLO64;
 * the additional system divider makes FOSC32 and FP/FCY16 MHz.
 * Reset FRC remains selected while PLL parameters are written. */
bool ck_touch_clock_is_ready(void)
{
    return OSCCONbits.COSC == 1u && OSCCONbits.NOSC == 1u &&
           OSCCONbits.OSWEN == 0u && OSCCONbits.LOCK == 1u &&
           CLKDIVbits.PLLPRE == 1u && CLKDIVbits.DOZEN == 0u &&
           CLKDIVbits.FRCDIV == 0u && PLLFBDbits.PLLFBDIV == 64u &&
           PLLDIVbits.POST1DIV == 4u && PLLDIVbits.POST2DIV == 2u;
}

mcu_hal_status_t ck_touch_clock_begin(void)
{
    if (OSCCONbits.COSC != 0u || OSCCONbits.OSWEN != 0u ||
        SPI1CON1Lbits.SPIEN || CCP9CON1Lbits.CCPON || PG1CONLbits.ON)
        return MCU_HAL_ESTATE;
    /* The host can observe a defined not-ready level during clock startup. */
    LATDbits.LATD9 = 0u;
    /* RD9 is digital-only on this exact device. */
    TRISDbits.TRISD9 = 0u;
    CLKDIVbits.FRCDIV = 0u;
    CLKDIVbits.DOZEN = 0u;
    CLKDIVbits.PLLPRE = 1u;
    PLLFBDbits.PLLFBDIV = 64u;
    PLLDIVbits.POST1DIV = 4u;
    PLLDIVbits.POST2DIV = 2u;
    PLLDIVbits.VCODIV = 0u;
    __builtin_write_OSCCONH(1u);
    __builtin_write_OSCCONL(OSCCON | 1u);
    return MCU_HAL_OK;
}

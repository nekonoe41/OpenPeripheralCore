#include "ak_touch_extender_internal.h"

static bool clock_owned;
static const uint8_t sensor_rp[] = {24u, 3u, 9u, 12u, 2u, 4u, 5u, 6u};

void ak_touch_hardware_quiesce(void) { IEC10bits.ITCIE = 0u; }

mcu_hal_status_t ak_touch_hardware_check(void)
{
    if (!clock_owned || !ak_te_timebase_valid() ||
        !PLL1CONbits.ON || !OSCCTRLbits.PLL1RDY || PLL1CONbits.COSC != 1u ||
        !PLL1CONbits.CLKRDY || PLL1CONbits.OSWEN || PLL1CONbits.DIVSWEN ||
        PLL1CONbits.PLLSWEN || PLL1CONbits.FOUTSWEN ||
        PLL1DIVbits.PLLFBDIV != 80u || PLL1DIVbits.PLLPRE != 1u ||
        VCO1DIVbits.INTDIV != 1u || !CLK6CONbits.ON || CLK6CONbits.COSC != 7u ||
        !CLK6CONbits.CLKRDY || CLK6CONbits.OSWEN || CLK6CONbits.DIVSWEN ||
        CLK6DIV != 0u || !AD5CONbits.ON || !AD5CONbits.ADRDY ||
        !ITCCON1bits.ON || !ITCCON1bits.CVDEN || !IEC10bits.ITCIE)
        return MCU_HAL_ESTATE;
    return MCU_HAL_OK;
}

/* PLL1 is reserved solely for the ITC/ADC5 clock. CPU stays on reset FRC8;
 * Timer1/SCCP1 use its standard peripheral clock /2 = 4 MHz. No generated
 * SYSTEM_Initialize is called. */
void ak_touch_hardware_stop(void)
{
    unsigned i;
    IEC10bits.ITCIE = 0u;
    ITCCON1bits.ON = 0u;
    AD5CONbits.ON = 0u;
    IFS10bits.ITCIF = 0u;
    if (clock_owned) {
        for (i = 0; i < AK_TOUCH_SENSOR_COUNT; ++i)
            ak_te_pin_input(sensor_rp[i], true);
        ak_te_pin_input(23u, false);
        CLK6CONbits.ON = 0u;
        PLL1CONbits.ON = 0u;
        OSCCTRLbits.PLL1EN = 0u;
        clock_owned = false;
    }
}

#define WAIT_CLOCK(condition) do { \
    while (condition) { \
        status = ak_te_deadline(&deadline); \
        if (status != MCU_HAL_OK) { ak_touch_hardware_stop(); return status; } \
    } \
} while (0)

mcu_hal_status_t ak_touch_hardware_start(void)
{
    /* Logical nodes 0..7: two QT7 buttons, QT7 slider, QT1 SC wheel. */
    mcu_hal_deadline_t deadline;
    mcu_hal_status_t status;
    unsigned i;
    if (clock_owned || PLL1CONbits.ON || CLK6CONbits.ON ||
        OSCCTRLbits.CLKLOCK || AD5CONbits.ON || ITCCON1bits.ON || IEC10bits.ITCIE)
        return MCU_HAL_ESTATE;
    status = mcu_hal_deadline_start(&deadline, 25000u); /* one 50 ms deadline */
    if (status != MCU_HAL_OK) return status;
    clock_owned = true;
    /* FRC8 * 80 = 640 MHz VCO, integer VCO divider /2 = 320 MHz CLKGEN6. */
    PLL1CONbits.ON = 1u;
    OSCCTRLbits.PLL1EN = 1u;
    WAIT_CLOCK(!OSCCTRLbits.PLL1RDY);
    PLL1CONbits.FSCMEN = 0u;
    VCO1DIVbits.INTDIV = 1u;
    PLL1DIVbits.PLLFBDIV = 80u;
    PLL1DIVbits.PLLPRE = 1u;
    PLL1DIVbits.POSTDIV1 = 4u;
    PLL1DIVbits.POSTDIV2 = 1u;
    PLL1CONbits.DIVSWEN = 1u; WAIT_CLOCK(PLL1CONbits.DIVSWEN);
    PLL1CONbits.NOSC = 1u;
    PLL1CONbits.OSWEN = 1u; WAIT_CLOCK(PLL1CONbits.OSWEN);
    PLL1CONbits.FOUTSWEN = 1u; WAIT_CLOCK(PLL1CONbits.FOUTSWEN);
    PLL1CONbits.PLLSWEN = 1u; WAIT_CLOCK(PLL1CONbits.PLLSWEN);
    WAIT_CLOCK(!PLL1CONbits.CLKRDY);
    CLK6DIV = 0u;
    CLK6CONbits.ON = 1u;
    CLK6CONbits.DIVSWEN = 1u; WAIT_CLOCK(CLK6CONbits.DIVSWEN);
    CLK6CONbits.NOSC = 7u;
    CLK6CONbits.OSWEN = 1u; WAIT_CLOCK(CLK6CONbits.OSWEN);
    WAIT_CLOCK(!CLK6CONbits.CLKRDY);
    for (i = 0; i < AK_TOUCH_SENSOR_COUNT; ++i) {
        if (!ak_te_pps_output(sensor_rp[i], 0u)) {
            ak_touch_hardware_stop(); return MCU_HAL_ESTATE;
        }
        ak_te_pin_input(sensor_rp[i], true);
    }
    /* QT7 J1-3 dedicated shield RB6/CVDTX6; Shield+ is disabled. The library
     * owns the shield's ITC function and direction after acquisition init. */
    if (!ak_te_pps_output(23u, 0u)) {
        ak_touch_hardware_stop(); return MCU_HAL_ESTATE;
    }
    ak_te_pin_input(23u, false);
    IPC40bits.ITCIP = 2u;
    IFS10bits.ITCIF = 0u;
    status = ak_te_deadline(&deadline);
    if (status != MCU_HAL_OK) ak_touch_hardware_stop();
    return status;
}
#undef WAIT_CLOCK

/* The vendor acquisition handler acknowledges ITC and sequences the real
 * ADC5 conversions. It calls the completion callback, which only sets a flag. */
extern void qtm_dspic33a_touch_handler_eoc(void);
void __attribute__((interrupt)) _ITCInterrupt(void)
{
    qtm_dspic33a_touch_handler_eoc();
}

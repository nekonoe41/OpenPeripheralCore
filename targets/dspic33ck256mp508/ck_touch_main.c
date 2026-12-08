#include <xc.h>
#include "ck_normal_extender.h"
#include "ck_touch_clock.h"
#include "ck_platform.h"

static ck_normal_extender_t image;
volatile mcu_hal_status_t ck_touch_boot_status = MCU_HAL_ESTATE;

static bool transport_clock_valid(void)
{
    return ck_hal_platform_is_ready() && !PMD2bits.CCP9MD && CCP9CON1Lbits.T32 == 1u &&
           CCP9CON1Lbits.TMRPS == 2u && CCP9CON1Lbits.CLKSEL == 0u &&
           CCP9PRL == UINT16_MAX && CCP9PRH == UINT16_MAX;
}

static void terminal_stop(void)
{
    pe_report_hardware_fault(&image.service, MCU_HAL_ESTATE);
    /* Independent of the failed monotonic source and HAL readiness checks. */
    LATD &= (uint16_t)~UINT16_C(0x0200);
    SPI1CON1Lbits.SPIEN = 0u;
    TRISD |= UINT16_C(0x0080);
    LATD &= (uint16_t)~UINT16_C(0x0020);
    PG1CONLbits.ON = 0u;
    PG1IOCONHbits.PENH = 0u;
    TRISB |= UINT16_C(0x4000);
    if (image.board.profile.touch)
        mcu_hal_touch_unbind(image.board.profile.touch);
    mcu_hal_time_unbind();
    image.transport.initialized = false;
    image.platform_ready = false;
    ck_touch_boot_status = MCU_HAL_ESTATE;
}

int main(void)
{
    bool attempted = false;
    const mcu_hal_status_t clock_start = ck_touch_clock_begin();
    ck_touch_boot_status = clock_start == MCU_HAL_OK ? MCU_HAL_EBUSY : clock_start;
    for (;;) {
        /* Oscillator startup is a nonblocking reset-entry state. With no clock
         * lock the image remains not-ready; no loop count is called a timeout. */
        if (!attempted && clock_start == MCU_HAL_OK && ck_touch_clock_is_ready()) {
            attempted = true;
            ck_touch_boot_status = ck_normal_extender_initialize(
                &image, ck_normal_extender_board());
        }
        if (image.transport.initialized) {
            if (!transport_clock_valid()) { terminal_stop(); continue; }
            ck_normal_extender_poll(&image);
            if (!transport_clock_valid()) { terminal_stop(); continue; }
            if (pe_spi_transport_ready(&image.transport)) ck_touch_boot_status = MCU_HAL_OK;
        }
    }
}

/* Fault injection into the native image's clock guard and terminal stop. */
#include <assert.h>
#include <stdio.h>
#define main ck_touch_firmware_main
#include "../../targets/dspic33ck256mp508/ck_touch_main.c"
#undef main
static bool source_ok = true;
static unsigned cancelled;
static bool time_unbound;
bool ck_hal_platform_is_ready(void) { return source_ok && CCP9CON1Lbits.CCPON; }
bool ck_touch_clock_is_ready(void) { return source_ok; }
mcu_hal_status_t ck_touch_clock_begin(void) { return MCU_HAL_OK; }
mcu_hal_status_t ck_normal_extender_initialize(ck_normal_extender_t *a,
        const ck_normal_extender_board_t *b) { (void)a; (void)b; return MCU_HAL_ESTATE; }
const ck_normal_extender_board_t *ck_normal_extender_board(void) { return NULL; }
void ck_normal_extender_poll(ck_normal_extender_t *a) { (void)a; }
bool pe_spi_transport_ready(const pe_spi_transport_t *a) { (void)a; return false; }
void mcu_hal_touch_unbind(mcu_hal_touch_t *t) { assert(t); ++cancelled; }
void mcu_hal_time_unbind(void) { time_unbound = true; }
void pe_report_hardware_fault(pe_t *p, mcu_hal_status_t cause)
{ assert(cause == MCU_HAL_ESTATE); p->faulted = true; p->armed = false; }
int main(void)
{
    mcu_hal_touch_t provider = {0};
    CCP9CON1Lbits.CCPON = 1u; CCP9CON1Lbits.T32 = 1u;
    CCP9CON1Lbits.TMRPS = 2u; CCP9CON1Lbits.CLKSEL = 0u;
    CCP9PRL = CCP9PRH = UINT16_MAX;
    assert(transport_clock_valid());
    CCP9CON1Lbits.CCPON = 0u; assert(!transport_clock_valid());
    CCP9CON1Lbits.CCPON = 1u;
    CCP9CON1Lbits.TMRPS = 1u; assert(!transport_clock_valid());
    CCP9CON1Lbits.TMRPS = 2u;
    PMD2bits.CCP9MD = 1u; assert(!transport_clock_valid());
    PMD2bits.CCP9MD = 0u;
    source_ok = false; assert(!transport_clock_valid());
    LATD = 0xffffu; TRISD = TRISB = 0u;
    PG1CONLbits.ON = 1u; PG1IOCONHbits.PENH = 1u; SPI1CON1Lbits.SPIEN = 1u;
    image.transport.initialized = image.platform_ready = true;
    image.service.armed = true;
    image.board.profile.touch = &provider;
    terminal_stop();
    assert((LATD & 0x0220u) == 0u && (LATD & 0xfddfu) == 0xfddfu);
    assert(!PG1CONLbits.ON && !PG1IOCONHbits.PENH && (TRISB & 0x4000u));
    assert(!SPI1CON1Lbits.SPIEN && (TRISD & 0x0080u));
    assert(!image.transport.initialized && !image.platform_ready && cancelled == 1u);
    assert(image.service.faulted && !image.service.armed && time_unbound);
    assert(ck_touch_boot_status == MCU_HAL_ESTATE);
    puts("CK clock/timebase fault closes outputs without elapsed time: PASS");
}

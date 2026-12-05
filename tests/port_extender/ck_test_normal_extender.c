#include <assert.h>
#include <stdio.h>
#include <string.h>
#include "xc.h"
#include "ck_normal_extender.h"
#include "ck_platform.h"

static ck_normal_extender_t image;
static unsigned epoch_calls;
static bool epoch_failure;
static uint32_t epoch_value = UINT32_C(0x12345678);

static mcu_hal_status_t reserve_epoch(uint32_t *epoch)
{
    ++epoch_calls;
    *epoch = epoch_value;
    return epoch_failure ? MCU_HAL_EIO : MCU_HAL_OK;
}

static ck_normal_extender_board_t board(void)
{
    ck_normal_extender_board_t b;
    memset(&b, 0, sizeof(b));
    b.authority = "HOST REGISTER FIXTURE ONLY; no hardware route approval";
    b.routing_reviewed = b.timing_reviewed = b.resources_reviewed = true;
    b.sck_rp = 72u; b.mosi_rp = 71u; b.miso_rp = 70u;
    b.ss_rp = 66u; b.ready_rp = 65u;
    b.max_sck_hz = 10000u; b.max_poll_us = 100u;
    b.min_ss_high_us = 1000u; b.min_ss_setup_us = 1000u;
    b.next_session = reserve_epoch;
    b.profile.capabilities = PE_CAP_GPIO | PE_CAP_PWM | PE_CAP_ADC;
    b.profile.lease_ticks = 1000000u;
    b.profile.gpio_pin = CK_GPIO_STATUS;
    b.profile.gpio_config.direction = MCU_HAL_GPIO_OUTPUT;
    b.profile.gpio_config.drive = MCU_HAL_GPIO_PUSH_PULL;
    b.profile.pwm_config.frequency_hz = 1000u;
    b.profile.pwm_config.duty_ppm = 500000u;
    b.profile.pwm_config.timeout_ticks = 5000u;
    b.profile.pwm_config.stop_state = MCU_HAL_PWM_STOP_HIGH_IMPEDANCE;
    b.profile.adc_config.reference = MCU_HAL_ADC_REF_VDD;
    b.profile.adc_config.reference_uv = 3300000u;
    b.profile.adc_config.timeout_ticks = 5000u;
    b.profile.adc_full_scale = 4095u;
    return b;
}

static void invalid_profiles(void)
{
    ck_normal_extender_board_t b = board();
    uint16_t old_tris = UINT16_MAX;
    TRISD = old_tris;
#if defined(CK_NORMAL_EXTENDER_DM330030)
    assert(ck_normal_extender_board() != NULL);
    assert(ck_normal_extender_board()->host_session);
    assert(ck_normal_extender_board()->evaluation_timing);
    assert(!ck_normal_extender_board()->timing_reviewed);
#else
    assert(ck_normal_extender_board() == NULL);
#endif
    assert(ck_hal_platform_initialize() == MCU_HAL_ESTATE);
    assert(ck_normal_extender_initialize(NULL, &b) == MCU_HAL_EINVAL);
    assert(ck_normal_extender_initialize(&image, NULL) == MCU_HAL_ESTATE);
    b.routing_reviewed = false;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ESTATE);
    b = board(); b.miso_rp = b.ss_rp;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_EINVAL);
    b = board(); b.ss_rp = CK_NE_GPIO_RP;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ENOTSUP);
#if defined(CK_NORMAL_EXTENDER_DM330030)
    b = board(); b.ss_rp = 67u;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ENOTSUP);
    b = board(); b.ss_rp = 68u;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ENOTSUP);
#endif
    b = board(); b.host_session = true; /* ambiguous session policy */
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ESTATE);
    b = board(); b.next_session = NULL; /* no session policy */
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ESTATE);
    b = board(); b.timing_reviewed = false; /* no timing policy */
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ESTATE);
    b = board(); b.ss_rp = 80u;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ENOTSUP);
    b = board(); b.max_sck_hz = 10001u;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ERANGE);
    b = board(); b.min_ss_setup_us = 1u;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ERANGE);
    b = board(); b.profile.gpio_pin = 123u;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ENOTSUP);
    b = board(); b.profile.adc_full_scale = 1023u;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ENOTSUP);
    b = board(); b.profile.adc_config.reference_uv = 5000000u;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ENOTSUP);
    b = board(); b.profile.pwm_config.frequency_hz = 4000000u;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ENOTSUP);
    b = board(); b.profile.pwm_config.timeout_ticks = b.profile.lease_ticks;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ENOTSUP);
    b = board(); b.profile.adc_config.timeout_ticks = b.profile.lease_ticks;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ENOTSUP);
    b = board(); b.profile.pwm_config.alignment = (mcu_hal_pwm_alignment_t)3;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ENOTSUP);
    b = board(); b.profile.pwm_config.polarity = (mcu_hal_pwm_polarity_t)3;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ENOTSUP);
    b = board(); b.profile.pwm_config.stop_state = (mcu_hal_pwm_stop_state_t)3;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ENOTSUP);
    b = board(); CLKDIVbits.FRCDIV = 1u;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ESTATE);
    CLKDIVbits.FRCDIV = 0u;
    assert(epoch_calls == 0u);
    epoch_failure = true;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_EIO);
    epoch_failure = false;
    epoch_value = 0u;
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_ESTATE);
    epoch_value = UINT32_C(0x12345678);
    assert(TRISD == old_tris && SPI1CON1L == 0u && CCP9CON1L == 0u);
}

static void start_frame(void)
{
    assert(pe_spi_transport_ready(&image.transport));
    assert(LATD & image.ready_mask);
    ck_ne_transmitted_count = 0u;
    PORTD &= (uint16_t)~image.ss_mask;
    ck_normal_extender_poll(&image);
    assert(!(LATD & image.ready_mask));
}

static void send_bytes(const uint8_t *request, size_t length)
{
    size_t i;
    for (i = 0u; i < length; ++i) {
        ck_ne_clock_advance(UINT32_C(8000000) / image.board.max_sck_hz);
        ck_ne_clock_byte(request[i % PE_FRAME_SIZE]);
        ck_normal_extender_poll(&image);
    }
}

static void end_frame(void)
{
    PORTD |= image.ss_mask;
    ck_normal_extender_poll(&image);
    assert(pe_spi_transport_ready(&image.transport));
    assert(LATD & image.ready_mask);
}

static void command(uint8_t op, uint32_t sequence, uint32_t arg)
{
    uint8_t request[PE_FRAME_SIZE], snapshot[PE_FRAME_SIZE];
    pe_make_request(request, op, image.service.session, sequence, arg);
    pe_spi_snapshot_reply(&image.service, snapshot);
    start_frame();
    send_bytes(request, PE_FRAME_SIZE);
    assert(ck_ne_transmitted_count == PE_FRAME_SIZE);
    assert(memcmp(ck_ne_transmitted, snapshot, PE_FRAME_SIZE) == 0);
    end_frame();
}

int main(void)
{
    ck_normal_extender_board_t b = board();
    uint8_t request[PE_FRAME_SIZE];
    mcu_hal_tick_t now;
    unsigned rejected;
    ck_mock_reset();
    invalid_profiles();
#if defined(CK_NORMAL_EXTENDER_DM330030)
    b = *ck_normal_extender_board();
    AMPCON1L = UINT16_MAX;
#endif
    PORTD = UINT16_MAX;
#if defined(CK_NORMAL_EXTENDER_DM330030)
    PORTD &= (uint16_t)~(UINT16_C(1) << (b.ss_rp - 64u));
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_EBUSY);
    assert(image.transport.initialized && !pe_spi_transport_ready(&image.transport));
    assert(!SPI1CON1Lbits.SPIEN && (TRISD & image.miso_mask));
    assert(!(LATD & image.ready_mask) && !(LATD & CK_NE_GPIO_MASK));
    assert(!image.service.armed && !PG1CONLbits.ON);
    ck_normal_extender_poll(&image);
    assert(!pe_spi_transport_ready(&image.transport));
    PORTD |= image.ss_mask;
    ck_normal_extender_poll(&image);
    assert(pe_spi_transport_ready(&image.transport));
#else
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_OK);
#endif
    assert(ck_hal_platform_is_ready());
    assert(ck_normal_extender_initialize(&image, &b) == MCU_HAL_EBUSY);
    assert(SPI1CON1L == UINT16_C(0x8181));
    assert((TRISD & (image.sck_mask | image.mosi_mask | image.ss_mask)) ==
           (image.sck_mask | image.mosi_mask | image.ss_mask));
    assert(!(TRISD & image.miso_mask));
    assert(RPINR20bits.SCK1R == b.sck_rp && RPINR20bits.SDI1R == b.mosi_rp);
    assert(RPINR21bits.SS1R == b.ss_rp);
    assert(((RPOR19 >> ((b.miso_rp & 1u) * 8u)) & 63u) == 5u);
    assert((RPOR20 & 63u) == 0u); /* no SCK output mapping */
    assert(CCP9CON1L == UINT16_C(0x8060));
    assert(CCP9PRL == UINT16_MAX && CCP9PRH == UINT16_MAX);
    assert(mcu_hal_time_resolution_us() == 1u);
    assert(PCLKCON == 0u && PG1CONLbits.CLKSEL == 2u);
    assert(PG1PER == 4000u && !PG1CONLbits.ON);
    assert(ADCON1Lbits.ADON && ADCON3Hbits.C0EN);

    CCP9TMRH = 12u; CCP9TMRL = UINT16_MAX; ck_ne_time_rollover = true;
    assert(mcu_hal_time_now(&now) == MCU_HAL_OK && now == UINT32_C(0x000d0000));
    CCP9TMRH = UINT16_MAX; CCP9TMRL = UINT16_MAX;
    assert(mcu_hal_time_now(&now) == MCU_HAL_OK && now == 0u);

#if defined(CK_NORMAL_EXTENDER_DM330030)
    /* The actual provider uses no fixed/volatile boot epoch. READY means the
     * safe endpoint is available, while outputs still require SESSION+ARM. */
    assert(b.sck_rp == 72u && b.mosi_rp == 70u && b.miso_rp == 71u);
    assert(b.ss_rp == 66u && b.ready_rp == 73u);
    assert(b.max_sck_hz == 1000u && b.profile.lease_ticks == 5000000u);
    assert(CK_NE_GPIO_MASK == UINT16_C(0x0020));
    assert(!(TRISD & CK_NE_GPIO_MASK) && (TRISD & UINT16_C(0x0018)) == UINT16_C(0x0018));
    assert(AMPCON1L == 0u && (TRISB & CK_PWM1H_MASK));
    assert(!image.service.session && !image.service.armed);
    command(PE_ARM, 1u, 0u);
    assert(!image.service.armed && !PG1CONLbits.ON && !(LATD & CK_NE_GPIO_MASK));
    pe_make_request(request, PE_SESSION, epoch_value, 0u, 0u);
    start_frame(); send_bytes(request, PE_FRAME_SIZE); end_frame();
    assert(image.service.session == epoch_value && !image.service.armed);
#endif

    command(PE_ARM, 1u, 0u);
    assert(image.service.armed && image.service.applied_sequence == 1u);
    pe_make_request(request, PE_GPIO_WRITE, image.service.session, 2u, 1u);
    start_frame(); send_bytes(request, PE_FRAME_SIZE);
    assert(!(LATD & CK_NE_GPIO_MASK)); /* application waits for SS rise */
    end_frame();
    assert(LATD & CK_NE_GPIO_MASK);
    command(PE_PWM_DUTY, 3u, 250000u);
    assert(PG1DC == 1000u);
    command(PE_PWM_START, 4u, 0u);
    assert(PG1CONLbits.ON && PG1CONLbits.CLKSEL == 2u);
    ck_mock_adc_result = 2048u;
    command(PE_ADC_READ, 5u, 0u);
    assert(image.service.result.data[0] == 2048u);
    assert(image.service.result.data[1] == 4095u);

    pe_make_request(request, PE_GPIO_WRITE, image.service.session, 6u, 0u);
    rejected = image.transport.rejected_frames;
    start_frame(); send_bytes(request, 47u); end_frame();
    assert(image.transport.rejected_frames == rejected + 1u);
    assert(image.service.accepted_sequence == 5u && (LATD & CK_NE_GPIO_MASK));
    start_frame(); send_bytes(request, 49u); end_frame();
    assert(image.transport.rejected_frames == rejected + 2u);
    assert(image.service.accepted_sequence == 5u);
    start_frame();
    assert(image.transport.hw.restart(&image) == MCU_HAL_EBUSY);
    send_bytes(request, PE_FRAME_SIZE);
    SPI1STATLbits.SPIROV = 1u;
    end_frame();
    assert(image.transport.rejected_frames == rejected + 3u);
    assert(SPI1STATLbits.SPIROV == 0u); /* restart recovered */
    command(PE_GPIO_WRITE, 6u, 0u);
    assert(!(LATD & CK_NE_GPIO_MASK));

    /* No traffic is required to expire outputs; hardware time advances. */
    ck_ne_clock_advance(b.profile.lease_ticks);
    ck_normal_extender_poll(&image);
    assert(!image.service.armed && image.service.health == PE_EXPIRED);
    assert(!PG1CONLbits.ON && !(LATD & CK_NE_GPIO_MASK));
    command(PE_ARM, 7u, 0u);
    command(PE_GPIO_WRITE, 8u, 1u);
    command(PE_PWM_START, 9u, 0u);
    assert(image.service.armed && PG1CONLbits.ON);
    CCP9CON1Lbits.CCPON = 0u;
    ck_normal_extender_poll(&image);
    assert(!image.service.armed && image.service.faulted);
    assert(!image.transport.initialized && !image.platform_ready && !mcu_hal_time_is_bound());
    assert(!PG1CONLbits.ON && !(LATD & CK_NE_GPIO_MASK));
    pe_spi_transport_stop(&image.transport);
    assert(!SPI1CON1Lbits.SPIEN && (TRISD & image.miso_mask));
    assert(!(LATD & image.ready_mask));
    puts("CK_NORMAL_EXTENDER_REGISTER_MOCK_PASS (no physical HIL)");
    return 0;
}

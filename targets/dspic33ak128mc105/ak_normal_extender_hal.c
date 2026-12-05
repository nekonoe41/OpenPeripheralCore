#include "ak_normal_extender_internal.h"
#include <stddef.h>

static bool gpio_open, pwm_open, pwm_running, adc_open, adc_clock_owned;
static mcu_hal_gpio_dir_t gpio_direction;
static mcu_hal_pwm_config_t pwm_config;
static mcu_hal_pwm_actual_t pwm_actual;
static mcu_hal_adc_config_t adc_config;

void ak_ne_hal_reset(void)
{
    gpio_open = pwm_open = pwm_running = adc_open = adc_clock_owned = false;
}
mcu_hal_status_t mcu_hal_gpio_configure(mcu_hal_gpio_t token,
                                      const mcu_hal_gpio_config_t *cfg)
{
    if (!cfg || token != AK_NORMAL_EXTENDER_GPIO_TOKEN) return MCU_HAL_EINVAL;
    if (!ak_ne_board || !(ak_ne_board->profile.capabilities & PE_CAP_GPIO)) return MCU_HAL_ESTATE;
    if ((cfg->direction != MCU_HAL_GPIO_INPUT && cfg->direction != MCU_HAL_GPIO_OUTPUT) ||
        cfg->drive != MCU_HAL_GPIO_PUSH_PULL ||
        cfg->analog || cfg->pull_up) return MCU_HAL_ENOTSUP;
    if (!ak_ne_pps_output(ak_ne_board->gpio_rp, 0u)) return MCU_HAL_ESTATE;
    if (cfg->direction == MCU_HAL_GPIO_OUTPUT)
        ak_ne_pin_output(ak_ne_board->gpio_rp, cfg->initial_level);
    else ak_ne_pin_input(ak_ne_board->gpio_rp, false);
    gpio_direction = cfg->direction; gpio_open = true;
    return MCU_HAL_OK;
}
mcu_hal_status_t mcu_hal_gpio_write(mcu_hal_gpio_t token, bool high)
{
    if (token != AK_NORMAL_EXTENDER_GPIO_TOKEN) return MCU_HAL_EINVAL;
    if (!gpio_open || !ak_ne_board || gpio_direction != MCU_HAL_GPIO_OUTPUT) return MCU_HAL_ESTATE;
    ak_ne_pin_write(ak_ne_board->gpio_rp, high); return MCU_HAL_OK;
}
mcu_hal_status_t mcu_hal_gpio_read(mcu_hal_gpio_t token, bool *high)
{
    if (!high || token != AK_NORMAL_EXTENDER_GPIO_TOKEN) return MCU_HAL_EINVAL;
    if (!gpio_open || !ak_ne_board) return MCU_HAL_ESTATE;
    *high = ak_ne_pin_read(ak_ne_board->gpio_rp); return MCU_HAL_OK;
}

static bool pwm_inactive(void)
{
    CCP1CON1bits.ON = 0u;
    if (ak_ne_board && (ak_ne_board->profile.capabilities & PE_CAP_PWM)) {
        ak_ne_pin_output(ak_ne_board->pwm_rp, false);
        return ak_ne_pps_output(ak_ne_board->pwm_rp, 0u);
    }
    return false;
}
static mcu_hal_status_t pwm_plan(const mcu_hal_pwm_config_t *cfg,
                               mcu_hal_pwm_actual_t *actual)
{
    const mcu_hal_pwm_constraints_t limits = {
        .source_clock_hz = 4000000u, .min_period_ticks = 2u,
        .max_period_ticks = 65535u, .prescalers = {1u, 4u, 16u, 64u},
        .prescaler_count = 4u, .supports_center_alignment = false,
        .never_exceed_requested_frequency = true
    };
    if (cfg->alignment != MCU_HAL_PWM_ALIGNMENT_EDGE ||
        cfg->polarity != MCU_HAL_PWM_POLARITY_ACTIVE_HIGH ||
        cfg->stop_state != MCU_HAL_PWM_STOP_INACTIVE) return MCU_HAL_ENOTSUP;
    return mcu_hal_pwm_quantize(cfg, &limits, actual);
}
static mcu_hal_status_t pwm_apply(void)
{
    mcu_hal_deadline_t d;
    mcu_hal_status_t s = mcu_hal_deadline_start(&d, pwm_config.timeout_ticks);
    if (s != MCU_HAL_OK) return s;
    /* Deliberate phase restart at duty changes; not phase-continuous PWM. */
    if (!pwm_inactive()) return MCU_HAL_ESTATE;
    CCP1CON1 = 0u; CCP1CON2 = 0u; CCP1CON3 = 0u;
    CCP1CON1bits.MOD = 5u;
    CCP1CON1bits.TMRPS = pwm_actual.prescaler == 1u ? 0u :
        pwm_actual.prescaler == 4u ? 1u : pwm_actual.prescaler == 16u ? 2u : 3u;
    CCP1TMR = 0u; CCP1PR = pwm_actual.period_ticks - 1u;
    CCP1RA = 0u; CCP1RB = pwm_actual.compare_ticks;
    while (CCP1STATbits.RAWIP || CCP1STATbits.RBWIP ||
           CCP1STATbits.TMRLWIP || CCP1STATbits.PRLWIP) {
        s = ak_ne_deadline(&d);
        if (s != MCU_HAL_OK) return s;
    }
    if (!pwm_running) return MCU_HAL_OK;
    /* GPIO endpoints avoid compare corner cases and enable glitches. */
    if (pwm_actual.compare_ticks == 0u ||
        pwm_actual.compare_ticks == pwm_actual.period_ticks) {
        ak_ne_pin_write(ak_ne_board->pwm_rp, pwm_actual.compare_ticks != 0u);
        return MCU_HAL_OK;
    }
    CCP1CON2bits.OCAEN = 1u;
    if (!ak_ne_pps_output(ak_ne_board->pwm_rp, 24u)) return MCU_HAL_ESTATE; /* DFP OCM1 */
    CCP1CON1bits.ON = 1u;
    return MCU_HAL_OK;
}
mcu_hal_status_t mcu_hal_pwm_open(uint8_t instance, uint8_t channel,
        const mcu_hal_pwm_config_t *cfg, mcu_hal_pwm_actual_t *actual)
{
    mcu_hal_status_t s;
    if (instance || channel || !cfg || !actual) return MCU_HAL_EINVAL;
    if (!ak_ne_board || !(ak_ne_board->profile.capabilities & PE_CAP_PWM)) return MCU_HAL_ESTATE;
    if (pwm_open) return MCU_HAL_EBUSY;
    s = pwm_plan(cfg, &pwm_actual); if (s != MCU_HAL_OK) return s;
    pwm_config = *cfg; pwm_running = false;
    s = pwm_apply(); if (s != MCU_HAL_OK) return s;
    pwm_open = true; *actual = pwm_actual; return MCU_HAL_OK;
}
mcu_hal_status_t mcu_hal_pwm_set_duty(uint8_t instance, uint8_t channel,
        uint32_t duty_ppm, mcu_hal_pwm_actual_t *actual)
{
    mcu_hal_pwm_config_t cfg;
    mcu_hal_pwm_actual_t planned;
    mcu_hal_status_t s;
    if (instance || channel || !actual) return MCU_HAL_EINVAL;
    if (!pwm_open) return MCU_HAL_ESTATE;
    cfg = pwm_config; cfg.duty_ppm = duty_ppm;
    s = pwm_plan(&cfg, &planned); if (s != MCU_HAL_OK) return s;
    pwm_config = cfg; pwm_actual = planned;
    s = pwm_apply(); if (s != MCU_HAL_OK) { pwm_running = false; pwm_inactive(); return s; }
    *actual = planned; return MCU_HAL_OK;
}
mcu_hal_status_t mcu_hal_pwm_start(uint8_t instance, uint8_t channel)
{
    mcu_hal_status_t s;
    if (instance || channel) return MCU_HAL_EINVAL;
    if (!pwm_open) return MCU_HAL_ESTATE;
    pwm_running = true; s = pwm_apply();
    if (s != MCU_HAL_OK) { pwm_running = false; pwm_inactive(); }
    return s;
}
mcu_hal_status_t mcu_hal_pwm_stop(uint8_t instance, uint8_t channel)
{
    if (instance || channel) return MCU_HAL_EINVAL;
    if (!pwm_open) return MCU_HAL_ESTATE;
    pwm_running = false; return pwm_inactive() ? MCU_HAL_OK : MCU_HAL_ESTATE;
}
void mcu_hal_pwm_close(uint8_t instance, uint8_t channel)
{
    if (instance || channel) return;
    if (pwm_open) pwm_inactive();
    pwm_running = pwm_open = false;
}

/* Waits share the ADC-open deadline; Timer1 runs independently at FRC/2/8. */
#define WAIT_CLOCK(expression) do { \
    while (expression) { \
        AK_NE_HOOK(AK_NE_CLOCK_WAIT); \
        status = ak_ne_deadline(deadline); \
        if (status != MCU_HAL_OK) return status; \
    } \
} while (0)
static mcu_hal_status_t adc_clock_start(const mcu_hal_deadline_t *deadline)
{
    mcu_hal_status_t status;
    if (PLL1CONbits.ON || CLK6CONbits.ON || OSCCTRLbits.CLKLOCK) return MCU_HAL_ESTATE;
    adc_clock_owned = true;
    /* DS70005539C example 15-3: FRC8 *80 => 640 MHz VCO, /2 => 320 MHz ADC input. */
    PLL1CONbits.ON = 1u; OSCCTRLbits.PLL1EN = 1u;
    WAIT_CLOCK(OSCCTRLbits.PLL1RDY == 0u);
    PLL1CONbits.FSCMEN = 0u;
    VCO1DIVbits.INTDIV = 1u;
    PLL1DIVbits.PLLFBDIV = 80u; PLL1DIVbits.PLLPRE = 1u;
    PLL1DIVbits.POSTDIV1 = 4u; PLL1DIVbits.POSTDIV2 = 1u;
    PLL1CONbits.DIVSWEN = 1u; WAIT_CLOCK(PLL1CONbits.DIVSWEN);
    PLL1CONbits.NOSC = 1u; PLL1CONbits.OSWEN = 1u; WAIT_CLOCK(PLL1CONbits.OSWEN);
    PLL1CONbits.FOUTSWEN = 1u; WAIT_CLOCK(PLL1CONbits.FOUTSWEN);
    PLL1CONbits.PLLSWEN = 1u; WAIT_CLOCK(PLL1CONbits.PLLSWEN);
    WAIT_CLOCK(PLL1CONbits.CLKRDY == 0u);
    CLK6DIV = 0u; CLK6CONbits.ON = 1u;
    CLK6CONbits.DIVSWEN = 1u; WAIT_CLOCK(CLK6CONbits.DIVSWEN);
    CLK6CONbits.NOSC = 7u; CLK6CONbits.OSWEN = 1u; WAIT_CLOCK(CLK6CONbits.OSWEN);
    WAIT_CLOCK(CLK6CONbits.CLKRDY == 0u);
    return ak_ne_deadline(deadline);
}
#undef WAIT_CLOCK
static void adc_off(void)
{
    AD1CONbits.ON = 0u;
    if (adc_clock_owned) {
        CLK6CONbits.ON = 0u; PLL1CONbits.ON = 0u; OSCCTRLbits.PLL1EN = 0u;
        adc_clock_owned = false;
    }
    adc_open = false;
}
mcu_hal_status_t mcu_hal_adc_open(uint8_t instance, const mcu_hal_adc_config_t *cfg)
{
    mcu_hal_deadline_t deadline;
    mcu_hal_status_t status;
    if (instance || !cfg || cfg->reference_uv == 0u) return MCU_HAL_EINVAL;
    if (!ak_ne_board || !(ak_ne_board->profile.capabilities & PE_CAP_ADC)) return MCU_HAL_ESTATE;
    if (adc_open) return MCU_HAL_EBUSY;
    if (cfg->reference != MCU_HAL_ADC_REF_VDD) return MCU_HAL_ENOTSUP;
    status = mcu_hal_deadline_start(&deadline, cfg->timeout_ticks);
    if (status != MCU_HAL_OK) return status;
    status = adc_clock_start(&deadline);
    if (status != MCU_HAL_OK) { adc_off(); return status; }
    if (!ak_ne_pps_output(AK_NORMAL_EXTENDER_ADC_RP, 0u)) { adc_off(); return MCU_HAL_ESTATE; }
    ak_ne_pin_input(AK_NORMAL_EXTENDER_ADC_RP, true);
    AD1CON = 0u; AD1CH0CON = 0u;
    /* STNDBY=0; MODE/OMODE is read-only status, despite old example code.
     * Keep reserved/test/reference-modification bits at reset values. */
    AD1CH0CONbits.TRG1SRC = 1u; AD1CH0CONbits.SAMC = 7u;
    AD1CH0CONbits.PINSEL = AK_NORMAL_EXTENDER_ADC_PINSEL;
    AD1CH0CONbits.LEFT = 0u;
    AD1CONbits.ON = 1u; AK_NE_HOOK(AK_NE_ADC_POWER);
    while (!AD1CONbits.ADRDY) {
        status = ak_ne_deadline(&deadline);
        if (status != MCU_HAL_OK) { adc_off(); return status; }
    }
    status = ak_ne_deadline(&deadline);
    if (status != MCU_HAL_OK) { adc_off(); return status; }
    adc_config = *cfg; adc_open = true; return MCU_HAL_OK;
}
mcu_hal_status_t mcu_hal_adc_read_raw(uint8_t instance, uint8_t channel, uint16_t *raw)
{
    mcu_hal_deadline_t deadline;
    mcu_hal_status_t status;
    volatile uint32_t discard;
    if (instance || channel || !raw) return MCU_HAL_EINVAL;
    if (!adc_open) return MCU_HAL_ESTATE;
    status = mcu_hal_deadline_start(&deadline, adc_config.timeout_ticks);
    if (status != MCU_HAL_OK) return status;
    if (AD1STATbits.CH0RDY) { discard = AD1CH0DATA; (void)discard; }
    AD1SWTRGbits.CH0TRG = 1u; AK_NE_HOOK(AK_NE_ADC_TRIGGER);
    while (!AD1STATbits.CH0RDY) {
        status = ak_ne_deadline(&deadline);
        if (status != MCU_HAL_OK) { adc_off(); return status; }
    }
    status = ak_ne_deadline(&deadline);
    if (status != MCU_HAL_OK) { adc_off(); return status; }
    *raw = (uint16_t)(AD1CH0DATA & 0x0fffu); return MCU_HAL_OK;
}
void mcu_hal_adc_close(uint8_t instance) { if (!instance && adc_open) adc_off(); }

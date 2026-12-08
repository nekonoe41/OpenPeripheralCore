#include "ak_touch_extender_internal.h"
#include <stddef.h>

static bool gpio_open, pwm_open, pwm_running;
static mcu_hal_gpio_dir_t gpio_direction;
static mcu_hal_pwm_config_t pwm_config;
static mcu_hal_pwm_actual_t pwm_actual;

void ak_te_hal_reset(void)
{
    gpio_open = pwm_open = pwm_running = false;
}
mcu_hal_status_t mcu_hal_gpio_configure(mcu_hal_gpio_t token,
                                      const mcu_hal_gpio_config_t *cfg)
{
    if (!cfg || token != AK_TOUCH_EXTENDER_GPIO_TOKEN) return MCU_HAL_EINVAL;
    if (!ak_te_board || !(ak_te_board->profile.capabilities & PE_CAP_GPIO)) return MCU_HAL_ESTATE;
    if ((cfg->direction != MCU_HAL_GPIO_INPUT && cfg->direction != MCU_HAL_GPIO_OUTPUT) ||
        cfg->drive != MCU_HAL_GPIO_PUSH_PULL ||
        cfg->analog || cfg->pull_up) return MCU_HAL_ENOTSUP;
    if (!ak_te_pps_output(ak_te_board->gpio_rp, 0u)) return MCU_HAL_ESTATE;
    if (cfg->direction == MCU_HAL_GPIO_OUTPUT)
        ak_te_pin_output(ak_te_board->gpio_rp, cfg->initial_level);
    else ak_te_pin_input(ak_te_board->gpio_rp, false);
    gpio_direction = cfg->direction; gpio_open = true;
    return MCU_HAL_OK;
}
mcu_hal_status_t mcu_hal_gpio_write(mcu_hal_gpio_t token, bool high)
{
    if (token != AK_TOUCH_EXTENDER_GPIO_TOKEN) return MCU_HAL_EINVAL;
    if (!gpio_open || !ak_te_board || gpio_direction != MCU_HAL_GPIO_OUTPUT) return MCU_HAL_ESTATE;
    ak_te_pin_write(ak_te_board->gpio_rp, high); return MCU_HAL_OK;
}
mcu_hal_status_t mcu_hal_gpio_read(mcu_hal_gpio_t token, bool *high)
{
    if (!high || token != AK_TOUCH_EXTENDER_GPIO_TOKEN) return MCU_HAL_EINVAL;
    if (!gpio_open || !ak_te_board) return MCU_HAL_ESTATE;
    *high = ak_te_pin_read(ak_te_board->gpio_rp); return MCU_HAL_OK;
}

static bool pwm_inactive(void)
{
    CCP1CON1bits.ON = 0u;
    if (ak_te_board && (ak_te_board->profile.capabilities & PE_CAP_PWM)) {
        ak_te_pin_output(ak_te_board->pwm_rp, false);
        return ak_te_pps_output(ak_te_board->pwm_rp, 0u);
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
        s = ak_te_deadline(&d);
        if (s != MCU_HAL_OK) return s;
    }
    if (!pwm_running) return MCU_HAL_OK;
    /* GPIO output limits avoid compare corner cases and enable glitches. */
    if (pwm_actual.compare_ticks == 0u ||
        pwm_actual.compare_ticks == pwm_actual.period_ticks) {
        ak_te_pin_write(ak_te_board->pwm_rp, pwm_actual.compare_ticks != 0u);
        return MCU_HAL_OK;
    }
    CCP1CON2bits.OCAEN = 1u;
    if (!ak_te_pps_output(ak_te_board->pwm_rp, 39u)) return MCU_HAL_ESTATE; /* DFP OCM1 */
    CCP1CON1bits.ON = 1u;
    return MCU_HAL_OK;
}
mcu_hal_status_t mcu_hal_pwm_open(uint8_t instance, uint8_t channel,
        const mcu_hal_pwm_config_t *cfg, mcu_hal_pwm_actual_t *actual)
{
    mcu_hal_status_t s;
    if (instance || channel || !cfg || !actual) return MCU_HAL_EINVAL;
    if (!ak_te_board || !(ak_te_board->profile.capabilities & PE_CAP_PWM)) return MCU_HAL_ESTATE;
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

/* No ordinary ADC is exposed: Touch owns ADC5 and its common clock. */
mcu_hal_status_t mcu_hal_adc_open(uint8_t instance, const mcu_hal_adc_config_t *cfg)
{ (void)instance; (void)cfg; return MCU_HAL_ENOTSUP; }
mcu_hal_status_t mcu_hal_adc_read_raw(uint8_t instance, uint8_t channel, uint16_t *raw)
{ (void)instance; (void)channel; if (raw) *raw = 0u; return MCU_HAL_ENOTSUP; }
void mcu_hal_adc_close(uint8_t instance) { (void)instance; }

#include "ak_foc_ethercat_board.h"
#include "mcu_hal/time.h"
#include "mcu_hal/gpio.h"
#include "mcu_hal/spi.h"
#include "mcu_hal/adc.h"
#include "mcu_hal/foc.h"
#include "mcu_hal/ethercat.h"

static mcu_hal_foc_t s_foc;
static mcu_hal_lan9253_t s_esc;
volatile mcu_hal_status_t ak_foc_ethercat_boot_status;

int main(void)
{
    const mcu_hal_spi_config_t spi_cfg = {
        .frequency_hz = AK_FOC_SPI_HZ,
        .mode = MCU_HAL_SPI_MODE0,
        .bit_order = MCU_HAL_SPI_MSB_FIRST,
        .cs_owner = MCU_HAL_SPI_CS_SOFTWARE,
        .timeout_ticks = 5000u
    };
    const mcu_hal_adc_config_t adc_cfg = {
        .reference = MCU_HAL_ADC_REF_VDD,
        .reference_uv = 3300000u,
        .timeout_ticks = 2500u
    };
    const mcu_hal_gpio_config_t gate_cfg = {
        .direction = MCU_HAL_GPIO_OUTPUT,
        .drive = MCU_HAL_GPIO_PUSH_PULL,
        .pull_up = false,
        .analog = false,
        .initial_level = false
    };
    mcu_hal_status_t st;

    st = ak_foc_platform_init();
    if (st == MCU_HAL_OK) st = mcu_hal_gpio_configure(AK_FOC_GPIO_GATE_EN, &gate_cfg);
    if (st == MCU_HAL_OK) st = mcu_hal_spi_open(0u, &spi_cfg);
    if (st == MCU_HAL_OK) st = mcu_hal_adc_open(0u, &adc_cfg);
    if (st == MCU_HAL_OK) st = mcu_hal_foc_init(&s_foc, MCU_HAL_FOC_PWM_PERIOD_TICKS,
                                                MCU_HAL_FOC_DEADTIME_MIN_TICKS, 8192, 512);
    if (st == MCU_HAL_OK) st = mcu_hal_foc_hw_open(MCU_HAL_FOC_PWM_PERIOD_TICKS,
                                                   MCU_HAL_FOC_DEADTIME_MIN_TICKS);
    if (st == MCU_HAL_OK) st = mcu_hal_lan9253_init(&s_esc, 0u, 25000u);

    ak_foc_ethercat_boot_status = st;
    if (st != MCU_HAL_OK) {
        ak_foc_platform_shutdown();
        for (;;) { }
    }

    for (;;) {
        mcu_hal_foc_input_t in;
        if (!ak_foc_timebase_valid()) {
            mcu_hal_foc_safe_stop(&s_foc, MCU_HAL_FOC_FAULT_CLOCK);
            mcu_hal_foc_hw_force_safe();
            (void)mcu_hal_gpio_write(AK_FOC_GPIO_GATE_EN, false);
            for (;;) { }
        }

        st = mcu_hal_lan9253_cycle(&s_esc, s_foc.fault_mask);
        if (st != MCU_HAL_OK || !s_esc.wdt_ok) {
            mcu_hal_foc_safe_stop(&s_foc, MCU_HAL_FOC_FAULT_ECAT_WDT);
        }

        if (mcu_hal_foc_hw_sample_currents(&in.ia_q15, &in.ib_q15, &in.vbus_raw) != MCU_HAL_OK) {
            mcu_hal_foc_safe_stop(&s_foc, MCU_HAL_FOC_FAULT_CLOCK);
        } else {
            in.id_ref_q15     = s_esc.rxpdo.target_id_q15;
            in.iq_ref_q15     = s_esc.rxpdo.target_iq_q15;
            in.angle_step_u16 = s_esc.rxpdo.angle_step_u16;
            in.enable_outputs = (s_esc.al_state == ECAT_AL_STATE_OP) &&
                                ((s_esc.rxpdo.controlword & 0x000Fu) == 0x000Fu);
            (void)mcu_hal_foc_step(&s_foc, &in);
        }

        (void)mcu_hal_gpio_write(AK_FOC_GPIO_GATE_EN, s_foc.outputs_enabled);
        mcu_hal_foc_hw_apply_pwm(s_foc.duty_u, s_foc.duty_v, s_foc.duty_w,
                                 s_esc.al_state, s_foc.fault_mask);

        s_esc.txpdo.statusword    = (uint16_t)((s_foc.outputs_enabled ? 0x0027u : 0x0040u) |
                                               (s_foc.fault_mask ? 0x0008u : 0x0000u));
        s_esc.txpdo.actual_id_q15 = s_foc.id_meas_q15;
        s_esc.txpdo.actual_iq_q15 = s_foc.iq_meas_q15;
        s_esc.txpdo.duty_u        = (uint16_t)s_foc.duty_u;
        s_esc.txpdo.duty_v        = (uint16_t)s_foc.duty_v;
        s_esc.txpdo.duty_w        = (uint16_t)s_foc.duty_w;
        s_esc.txpdo.fault_mask    = s_foc.fault_mask;
    }
}

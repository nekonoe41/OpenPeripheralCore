#include <assert.h>
#include <stdio.h>
#include <xc.h>
#include "../../targets/pic32cm1216mc00048/mc_normal_extender_pins.h"
#include "../../targets/pic32cm1216mc00048/mc_platform.h"

mc_mock_sercom_t mc_mock_sercom, mc_mock_sercom1;
mc_mock_port_t mc_mock_port;
mc_mock_gclk_t mc_mock_gclk;
mc_mock_mclk_t mc_mock_mclk;
mc_mock_osc_t mc_mock_osc;
mc_mock_systick_t mc_mock_systick;
uint32_t mc_mock_primask;

int main(void)
{
    mcu_hal_gpio_config_t cfg = {0};
    const mcu_hal_gpio_t pin = PIC32CM_MC_GPIO_STATUS;
    const uint32_t bit = UINT32_C(1) << 20u;
    bool level = false;
    assert(pin == 0x14u && PIC32CM_MC_GPIO_STATUS_PIN == 20u);
    cfg.direction = MCU_HAL_GPIO_OUTPUT;
    cfg.drive = MCU_HAL_GPIO_PUSH_PULL;
    assert(mc_hal_gpio_configure_token(0x13u, &cfg) == MCU_HAL_ENOTSUP);
    assert(PORT_REGS->GROUP[0].PORT_DIRSET == 0u);
    assert(mc_hal_gpio_configure_token(pin, &cfg) == MCU_HAL_OK);
    assert(PORT_REGS->GROUP[0].PORT_OUTCLR == bit);
    assert(PORT_REGS->GROUP[0].PORT_DIRSET == bit);
    assert(PORT_REGS->GROUP[0].PORT_PINCFG[20] == 0u);
    assert(mc_hal_gpio_write_token(pin, true) == MCU_HAL_OK);
    assert(PORT_REGS->GROUP[0].PORT_OUTSET == bit);
    assert(mc_hal_gpio_write_token(pin, false) == MCU_HAL_OK);
    assert(PORT_REGS->GROUP[0].PORT_OUTCLR == bit);
    cfg.drive = MCU_HAL_GPIO_OPEN_DRAIN;
    cfg.initial_level = true;
    assert(mc_hal_gpio_configure_token(pin, &cfg) == MCU_HAL_OK);
    assert(PORT_REGS->GROUP[0].PORT_DIRCLR == bit);
    assert(mc_hal_gpio_write_token(pin, false) == MCU_HAL_OK);
    assert(PORT_REGS->GROUP[0].PORT_DIRSET == bit);
    cfg.direction = MCU_HAL_GPIO_INPUT;
    cfg.pull_up = true;
    assert(mc_hal_gpio_configure_token(pin, &cfg) == MCU_HAL_OK);
    assert(PORT_REGS->GROUP[0].PORT_PINCFG[20] ==
           (PORT_PINCFG_INEN_Msk | PORT_PINCFG_PULLEN_Msk));
    PORT_REGS->GROUP[0].PORT_IN = bit;
    assert(mc_hal_gpio_read_token(pin, &level) == MCU_HAL_OK && level);
    assert(mc_hal_gpio_write_token(pin, false) == MCU_HAL_ESTATE);
    /* Native PWM remains PA08 and does not configure the SPI SCK pin. */
    mc_hal_pwm_route(false, true, false);
    assert(PORT_REGS->GROUP[0].PORT_DIRCLR == (UINT32_C(1) << 8u));
    mc_hal_pwm_route(true, false, false);
    assert(PORT_REGS->GROUP[0].PORT_PMUX[4] == 4u);
    assert(PORT_REGS->GROUP[0].PORT_PINCFG[19] == 0u);
    puts("MC EV15N46A native GPIO composition: PASS (not HIL)");
    return 0;
}

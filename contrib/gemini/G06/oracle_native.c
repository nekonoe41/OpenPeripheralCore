/* SPDX-License-Identifier: Apache-2.0
 * OpenPeripheralCore G06 Independent Specification Oracle
 * Strict contract-enforcing native HAL oracle backend.
 */
#include <string.h>

#include "oracle_native.h"

g06_oracle_native_t g06_oracle;
static mcu_hal_tick_t s_oracle_tick;

static mcu_hal_tick_t oracle_now(void)
{
    return s_oracle_tick++;
}

void g06_oracle_reset(void)
{
    memset(&g06_oracle, 0, sizeof(g06_oracle));
    g06_oracle.enforce_spi_open_state = true;
    g06_oracle.enforce_spi_close_on_fault = true;
    g06_oracle.enforce_spi_nonzero_freq = true;
    g06_oracle.enforce_i2c_open_state = true;
    g06_oracle.enforce_i2c_7bit_range = true;
    g06_oracle.enforce_time_bound = true;

    g06_oracle.gpio_configure_status = MCU_HAL_OK;
    g06_oracle.gpio_write_status = MCU_HAL_OK;
    g06_oracle.gpio_read_status = MCU_HAL_OK;

    g06_oracle.spi_reply = UINT8_C(0xA5);
    g06_oracle.spi_open_status = MCU_HAL_OK;
    g06_oracle.spi_transfer_status = MCU_HAL_OK;

    g06_oracle.i2c_reply = UINT8_C(0x5A);
    g06_oracle.i2c_open_status = MCU_HAL_OK;
    g06_oracle.i2c_transfer_status = MCU_HAL_OK;

    s_oracle_tick = 0u;
}

void g06_oracle_bind_default_time(void)
{
    const mcu_hal_time_source_t src = { oracle_now, UINT32_C(100) };
    mcu_hal_time_unbind();
    s_oracle_tick = 0u;
    (void)mcu_hal_time_bind(&src);
}

g06_oracle_pin_t *g06_oracle_pin_get(mcu_hal_gpio_t token)
{
    size_t i;
    g06_oracle_pin_t *free_slot = NULL;
    for (i = 0u; i < G06_ORACLE_MAX_PINS; ++i) {
        if (g06_oracle.pins[i].used && g06_oracle.pins[i].token == token) {
            return &g06_oracle.pins[i];
        }
        if (!g06_oracle.pins[i].used && free_slot == NULL) {
            free_slot = &g06_oracle.pins[i];
        }
    }
    if (free_slot == NULL) {
        return NULL;
    }
    memset(free_slot, 0, sizeof(*free_slot));
    free_slot->used = true;
    free_slot->token = token;
    return free_slot;
}

/* ------------------------------------------------------------------------- */
/* GPIO                                                                       */
/* ------------------------------------------------------------------------- */

mcu_hal_status_t mcu_hal_gpio_configure(
    mcu_hal_gpio_t pin,
    const mcu_hal_gpio_config_t *cfg)
{
    g06_oracle_pin_t *slot;
    ++g06_oracle.gpio_configure_calls;
    if (cfg == NULL) {
        return MCU_HAL_EINVAL;
    }
    if (g06_oracle.gpio_configure_status != MCU_HAL_OK) {
        return g06_oracle.gpio_configure_status;
    }
    slot = g06_oracle_pin_get(pin);
    if (slot == NULL) {
        return MCU_HAL_EINVAL;
    }
    if (slot->reserved_by_peripheral) {
        return MCU_HAL_EBUSY;
    }
    slot->config = *cfg;
    slot->level = cfg->initial_level;
    return MCU_HAL_OK;
}

mcu_hal_status_t mcu_hal_gpio_write(mcu_hal_gpio_t pin, bool level)
{
    g06_oracle_pin_t *slot;
    ++g06_oracle.gpio_write_calls;
    if (g06_oracle.gpio_write_status != MCU_HAL_OK) {
        return g06_oracle.gpio_write_status;
    }
    slot = g06_oracle_pin_get(pin);
    if (slot == NULL) {
        return MCU_HAL_EINVAL;
    }
    if (slot->reserved_by_peripheral) {
        return MCU_HAL_EBUSY;
    }
    slot->level = level;
    return MCU_HAL_OK;
}

mcu_hal_status_t mcu_hal_gpio_read(mcu_hal_gpio_t pin, bool *level)
{
    g06_oracle_pin_t *slot;
    ++g06_oracle.gpio_read_calls;
    if (level == NULL) {
        return MCU_HAL_EINVAL;
    }
    if (g06_oracle.gpio_read_status != MCU_HAL_OK) {
        return g06_oracle.gpio_read_status;
    }
    slot = g06_oracle_pin_get(pin);
    if (slot == NULL) {
        return MCU_HAL_EINVAL;
    }
    *level = slot->config.direction == MCU_HAL_GPIO_OUTPUT ?
        slot->level : slot->input_sense;
    return MCU_HAL_OK;
}

/* ------------------------------------------------------------------------- */
/* SPI                                                                        */
/* ------------------------------------------------------------------------- */

mcu_hal_status_t mcu_hal_spi_open(
    uint8_t bus,
    const mcu_hal_spi_config_t *cfg)
{
    ++g06_oracle.spi_open_calls;
    g06_oracle.last_spi_bus = bus;
    if (cfg == NULL || bus >= G06_ORACLE_MAX_BUSES) {
        return MCU_HAL_EINVAL;
    }
    g06_oracle.last_spi_config = *cfg;
    if (g06_oracle.enforce_time_bound && !mcu_hal_time_is_bound()) {
        return MCU_HAL_ESTATE;
    }
    if (!mcu_hal_timeout_is_valid(cfg->timeout_ticks)) {
        return MCU_HAL_EINVAL;
    }
    if (g06_oracle.enforce_spi_nonzero_freq && cfg->frequency_hz == 0u) {
        return MCU_HAL_EINVAL;
    }
    if (g06_oracle.spi_reject_lsb_first &&
        cfg->bit_order == MCU_HAL_SPI_LSB_FIRST) {
        return MCU_HAL_ENOTSUP;
    }
    if (g06_oracle.spi_open_status != MCU_HAL_OK) {
        return g06_oracle.spi_open_status;
    }
    g06_oracle.spi_is_open[bus] = true;
    return MCU_HAL_OK;
}

mcu_hal_status_t mcu_hal_spi_transfer(
    uint8_t bus,
    const mcu_hal_spi_transfer_t *xfer)
{
    size_t i;
    ++g06_oracle.spi_transfer_calls;
    g06_oracle.last_spi_bus = bus;
    if (xfer == NULL || bus >= G06_ORACLE_MAX_BUSES || xfer->length == 0u) {
        return MCU_HAL_EINVAL;
    }
    if (g06_oracle.enforce_spi_open_state && !g06_oracle.spi_is_open[bus]) {
        return MCU_HAL_ESTATE;
    }
    g06_oracle.last_spi_length = xfer->length;
    for (i = 0u; i < xfer->length; ++i) {
        const uint8_t tx_byte = xfer->tx == NULL ? xfer->fill_byte : xfer->tx[i];
        if (i < G06_ORACLE_BUF_CAP) {
            g06_oracle.last_spi_tx[i] = tx_byte;
        }
        if (xfer->rx != NULL) {
            xfer->rx[i] = (uint8_t)(g06_oracle.spi_reply + i);
        }
    }
    if (g06_oracle.enforce_spi_close_on_fault &&
        (g06_oracle.spi_transfer_status == MCU_HAL_ETIMEOUT ||
         g06_oracle.spi_transfer_status == MCU_HAL_EIO)) {
        /* HAL_CONTRACT.md: On SPI timeout or I/O fault the backend disables
         * the transfer engine and closes the instance; reopen before retrying. */
        g06_oracle.spi_is_open[bus] = false;
    }
    return g06_oracle.spi_transfer_status;
}

void mcu_hal_spi_close(uint8_t bus)
{
    ++g06_oracle.spi_close_calls;
    g06_oracle.last_spi_bus = bus;
    if (bus < G06_ORACLE_MAX_BUSES) {
        g06_oracle.spi_is_open[bus] = false;
    }
}

/* ------------------------------------------------------------------------- */
/* I2C                                                                        */
/* ------------------------------------------------------------------------- */

mcu_hal_status_t mcu_hal_i2c_open(
    uint8_t bus,
    const mcu_hal_i2c_config_t *cfg)
{
    ++g06_oracle.i2c_open_calls;
    g06_oracle.last_i2c_bus = bus;
    if (cfg == NULL || bus >= G06_ORACLE_MAX_BUSES) {
        return MCU_HAL_EINVAL;
    }
    g06_oracle.last_i2c_config = *cfg;
    if (g06_oracle.enforce_time_bound && !mcu_hal_time_is_bound()) {
        return MCU_HAL_ESTATE;
    }
    if (cfg->frequency_hz == 0u || !mcu_hal_timeout_is_valid(cfg->timeout_ticks)) {
        return MCU_HAL_EINVAL;
    }
    if (g06_oracle.i2c_open_status != MCU_HAL_OK) {
        return g06_oracle.i2c_open_status;
    }
    g06_oracle.i2c_is_open[bus] = true;
    return MCU_HAL_OK;
}

mcu_hal_status_t mcu_hal_i2c_transfer(
    uint8_t bus,
    const mcu_hal_i2c_transfer_t *xfer)
{
    size_t i;
    ++g06_oracle.i2c_transfer_calls;
    g06_oracle.last_i2c_bus = bus;
    if (xfer == NULL || bus >= G06_ORACLE_MAX_BUSES) {
        return MCU_HAL_EINVAL;
    }
    if (g06_oracle.enforce_i2c_open_state && !g06_oracle.i2c_is_open[bus]) {
        return MCU_HAL_ESTATE;
    }
    if (g06_oracle.enforce_i2c_7bit_range &&
        (xfer->address < UINT16_C(0x08) || xfer->address > UINT16_C(0x77))) {
        return MCU_HAL_EINVAL;
    }
    if ((xfer->write_length > 0u && xfer->write_data == NULL) ||
        (xfer->read_length > 0u && xfer->read_data == NULL) ||
        (xfer->write_length == 0u && xfer->read_length == 0u)) {
        return MCU_HAL_EINVAL;
    }
    g06_oracle.last_i2c_address = xfer->address;
    g06_oracle.last_i2c_write_length = xfer->write_length;
    g06_oracle.last_i2c_read_length = xfer->read_length;
    for (i = 0u; i < xfer->write_length && i < G06_ORACLE_BUF_CAP; ++i) {
        g06_oracle.last_i2c_write[i] = xfer->write_data[i];
    }
    for (i = 0u; i < xfer->read_length; ++i) {
        xfer->read_data[i] = (uint8_t)(g06_oracle.i2c_reply + i);
    }
    return g06_oracle.i2c_transfer_status;
}

void mcu_hal_i2c_close(uint8_t bus)
{
    ++g06_oracle.i2c_close_calls;
    g06_oracle.last_i2c_bus = bus;
    if (bus < G06_ORACLE_MAX_BUSES) {
        g06_oracle.i2c_is_open[bus] = false;
    }
}

/* ------------------------------------------------------------------------- */
/* Minimal link stubs for unrelated peripherals in stm32_hal_compat.c         */
/* ------------------------------------------------------------------------- */

mcu_hal_status_t mcu_hal_adc_open(uint8_t instance, const mcu_hal_adc_config_t *cfg)
{
    (void)instance;
    (void)cfg;
    return MCU_HAL_ENOTSUP;
}

mcu_hal_status_t mcu_hal_adc_read_raw(uint8_t instance, uint8_t channel, uint16_t *raw)
{
    (void)instance;
    (void)channel;
    (void)raw;
    return MCU_HAL_ENOTSUP;
}

void mcu_hal_adc_close(uint8_t instance)
{
    (void)instance;
}

mcu_hal_status_t mcu_hal_pwm_open(
    uint8_t instance, uint8_t channel,
    const mcu_hal_pwm_config_t *cfg, mcu_hal_pwm_actual_t *actual)
{
    (void)instance;
    (void)channel;
    (void)cfg;
    (void)actual;
    return MCU_HAL_ENOTSUP;
}

mcu_hal_status_t mcu_hal_pwm_set_duty(
    uint8_t instance, uint8_t channel,
    uint32_t duty_ppm, mcu_hal_pwm_actual_t *actual)
{
    (void)instance;
    (void)channel;
    (void)duty_ppm;
    (void)actual;
    return MCU_HAL_ENOTSUP;
}

mcu_hal_status_t mcu_hal_pwm_start(uint8_t instance, uint8_t channel)
{
    (void)instance;
    (void)channel;
    return MCU_HAL_ENOTSUP;
}

mcu_hal_status_t mcu_hal_pwm_stop(uint8_t instance, uint8_t channel)
{
    (void)instance;
    (void)channel;
    return MCU_HAL_ENOTSUP;
}

void mcu_hal_pwm_close(uint8_t instance, uint8_t channel)
{
    (void)instance;
    (void)channel;
}

mcu_hal_status_t mcu_hal_wdt_get_capability(mcu_hal_wdt_capability_t *cap)
{
    (void)cap;
    return MCU_HAL_ENOTSUP;
}

mcu_hal_status_t mcu_hal_wdt_kick(void)
{
    return MCU_HAL_ENOTSUP;
}

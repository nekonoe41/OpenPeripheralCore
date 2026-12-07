/* SPDX-License-Identifier: Apache-2.0
 * OpenPeripheralCore G06 Independent Specification Oracle
 * Strict contract-enforcing native HAL oracle backend (distinct from tests/compat/mock_native.c).
 */
#ifndef G06_ORACLE_NATIVE_H
#define G06_ORACLE_NATIVE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "mcu_hal/adc.h"
#include "mcu_hal/gpio.h"
#include "mcu_hal/i2c.h"
#include "mcu_hal/pwm.h"
#include "mcu_hal/spi.h"
#include "mcu_hal/status.h"
#include "mcu_hal/time.h"
#include "mcu_hal/wdt.h"

#define G06_ORACLE_MAX_BUSES 4u
#define G06_ORACLE_MAX_PINS  32u
#define G06_ORACLE_BUF_CAP   512u

typedef struct {
    bool used;
    mcu_hal_gpio_t token;
    mcu_hal_gpio_config_t config;
    bool level;
    bool input_sense;
    bool reserved_by_peripheral;
} g06_oracle_pin_t;

typedef struct {
    /* Strict contract enforcement switches */
    bool enforce_spi_open_state;
    bool enforce_spi_close_on_fault;
    bool enforce_spi_nonzero_freq;
    bool enforce_i2c_open_state;
    bool enforce_i2c_7bit_range;
    bool enforce_time_bound;

    /* GPIO tracking & error injection */
    unsigned gpio_configure_calls;
    unsigned gpio_write_calls;
    unsigned gpio_read_calls;
    mcu_hal_status_t gpio_configure_status;
    mcu_hal_status_t gpio_write_status;
    mcu_hal_status_t gpio_read_status;
    g06_oracle_pin_t pins[G06_ORACLE_MAX_PINS];

    /* SPI tracking & error injection */
    unsigned spi_open_calls;
    unsigned spi_transfer_calls;
    unsigned spi_close_calls;
    bool spi_is_open[G06_ORACLE_MAX_BUSES];
    uint8_t last_spi_bus;
    mcu_hal_spi_config_t last_spi_config;
    uint8_t last_spi_tx[G06_ORACLE_BUF_CAP];
    size_t last_spi_length;
    uint8_t spi_reply;
    bool spi_reject_lsb_first;
    mcu_hal_status_t spi_open_status;
    mcu_hal_status_t spi_transfer_status;

    /* I2C tracking & error injection */
    unsigned i2c_open_calls;
    unsigned i2c_transfer_calls;
    unsigned i2c_close_calls;
    bool i2c_is_open[G06_ORACLE_MAX_BUSES];
    uint8_t last_i2c_bus;
    mcu_hal_i2c_config_t last_i2c_config;
    uint16_t last_i2c_address;
    uint8_t last_i2c_write[G06_ORACLE_BUF_CAP];
    size_t last_i2c_write_length;
    size_t last_i2c_read_length;
    uint8_t i2c_reply;
    mcu_hal_status_t i2c_open_status;
    mcu_hal_status_t i2c_transfer_status;
} g06_oracle_native_t;

extern g06_oracle_native_t g06_oracle;

void g06_oracle_reset(void);
void g06_oracle_bind_default_time(void);
g06_oracle_pin_t *g06_oracle_pin_get(mcu_hal_gpio_t token);

#endif

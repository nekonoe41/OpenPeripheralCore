/* SPDX-License-Identifier: Apache-2.0
 * OpenPeripheralCore G06 Independent Specification Oracle
 * Differential test linking tests/compat/mock_native.c to prove which behaviors
 * are mock-derived (tests/compat/mock_native.c) vs implementation-derived (compat/).
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "stm32f4xx_hal.h"
#include "mcu_hal_cmsis_driver.h"
#include "mcu_hal/time.h"
#include "mock_native.h"

static unsigned s_passed;
static unsigned s_failed;
static mcu_hal_tick_t s_tick;

static mcu_hal_tick_t mock_now(void) { return s_tick++; }

#define DIFF_CHECK(id, cond)                                                  \
    do {                                                                      \
        if (cond) {                                                           \
            ++s_passed;                                                       \
        } else {                                                              \
            ++s_failed;                                                       \
            fprintf(stderr, "[FAIL] %s (%s:%d): %s\n",                        \
                    (id), __FILE__, __LINE__, #cond);                         \
        }                                                                     \
    } while (0)

static void fixture_reset(void)
{
    const mcu_hal_time_source_t ts = { mock_now, UINT32_C(100) };
    mcu_hal_time_unbind();
    mock_native_reset();
    mcu_hal_cmsis_reset();
    s_tick = 0u;
    (void)mcu_hal_time_bind(&ts);
    (void)HAL_Init();
}

int main(void)
{
    uint8_t big_buf[129];
    memset(big_buf, 0x5Au, sizeof(big_buf));

    /* --------------------------------------------------------------------- */
    /* MOCK-01: 128-byte SPI buffer limit is MOCK-DERIVED, not compat-derived */
    /* --------------------------------------------------------------------- */
    {
        SPI_HandleTypeDef h;
        fixture_reset();
        (void)mcu_hal_stm32_clock_bind(SPI1, 8000000u);
        memset(&h, 0, sizeof(h));
        h.Instance = SPI1;
        h.Init.Mode = SPI_MODE_MASTER;
        h.Init.Direction = SPI_DIRECTION_2LINES;
        h.Init.DataSize = SPI_DATASIZE_8BIT;
        h.Init.NSS = SPI_NSS_SOFT;
        h.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_8;
        DIFF_CHECK("MOCK-01a: STM32 SPI Init OK", HAL_SPI_Init(&h) == HAL_OK);
        DIFF_CHECK("MOCK-01b: 129B SPI TX rejected by mock_native.c (not compat)",
            HAL_SPI_Transmit(&h, big_buf, 129u, 10u) == HAL_ERROR &&
            mcu_hal_stm32_last_status() == MCU_HAL_EINVAL &&
            mock_native.spi_transfer_calls == 0u);
    }

    /* --------------------------------------------------------------------- */
    /* MOCK-02: 128-byte I2C write limit is MOCK-DERIVED, not compat-derived */
    /* --------------------------------------------------------------------- */
    {
        const mcu_hal_stm32_i2c_binding_t bind = { 0u, 400000u, 20u };
        I2C_HandleTypeDef h;
        fixture_reset();
        (void)mcu_hal_stm32_i2c_bind(I2C1, &bind);
        memset(&h, 0, sizeof(h));
        h.Instance = I2C1;
        h.Init.ClockSpeed = 400000u;
        h.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
        DIFF_CHECK("MOCK-02a: STM32 I2C Init OK", HAL_I2C_Init(&h) == HAL_OK);
        DIFF_CHECK("MOCK-02b: 129B I2C TX rejected by mock_native.c (not compat)",
            HAL_I2C_Master_Transmit(&h, 0xA0u, big_buf, 129u, 10u) == HAL_ERROR &&
            mcu_hal_stm32_last_status() == MCU_HAL_EINVAL &&
            mock_native.i2c_transfer_calls == 0u);
    }

    /* --------------------------------------------------------------------- */
    /* MOCK-03: raw mock is permissive, but STM32 rejects zero frequency.   */
    /* --------------------------------------------------------------------- */
    {
        SPI_HandleTypeDef h;
        fixture_reset();
        (void)mcu_hal_stm32_clock_bind(SPI1, 100u); /* 100 / 256 == 0 Hz */
        memset(&h, 0, sizeof(h));
        h.Instance = SPI1;
        h.Init.Mode = SPI_MODE_MASTER;
        h.Init.Direction = SPI_DIRECTION_2LINES;
        h.Init.DataSize = SPI_DATASIZE_8BIT;
        h.Init.NSS = SPI_NSS_SOFT;
        h.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_256;
        DIFF_CHECK("MOCK-03a: STM32 rejects a zero computed bus frequency",
            HAL_SPI_Init(&h) == HAL_ERROR &&
            mcu_hal_stm32_last_status() == MCU_HAL_EINVAL && !h.CompatOpen);
        const mcu_hal_spi_config_t invalid = { .timeout_ticks = 10u };
        DIFF_CHECK("MOCK-03b: raw mock still accepts zero frequency",
            mcu_hal_spi_open(0u, &invalid) == MCU_HAL_OK &&
            mock_native.spi_config.frequency_hz == 0u);
    }

    /* --------------------------------------------------------------------- */
    /* MOCK-04: raw mock accepts reserved 7-bit address 0x00; shim does not. */
    /* --------------------------------------------------------------------- */
    {
        const mcu_hal_stm32_i2c_binding_t bind = { 0u, 400000u, 20u };
        I2C_HandleTypeDef h;
        uint8_t byte = 0xAAu;
        fixture_reset();
        (void)mcu_hal_stm32_i2c_bind(I2C1, &bind);
        memset(&h, 0, sizeof(h));
        h.Instance = I2C1;
        h.Init.ClockSpeed = 400000u;
        h.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
        DIFF_CHECK("MOCK-04a: STM32 I2C Init OK", HAL_I2C_Init(&h) == HAL_OK);
        DIFF_CHECK("MOCK-04b: STM32 rejects reserved 7-bit address before native transfer",
            HAL_I2C_Master_Transmit(&h, 0x00u, &byte, 1u, 10u) == HAL_ERROR &&
            mcu_hal_stm32_last_status() == MCU_HAL_EINVAL &&
            mock_native.i2c_transfer_calls == 0u);
        const mcu_hal_i2c_transfer_t reserved = { .address = 0u,
            .write_data = &byte, .write_length = 1u };
        DIFF_CHECK("MOCK-04c: raw mock still accepts reserved 7-bit address",
            mcu_hal_i2c_transfer(0u, &reserved) == MCU_HAL_OK &&
            mock_native.i2c_address == 0x00u);
    }

    /* --------------------------------------------------------------------- */
    /* MOCK-05: mock_native.c masks SPI timeout auto-close contract          */
    /* --------------------------------------------------------------------- */
    {
        SPI_HandleTypeDef h;
        uint8_t byte = 0x55u;
        fixture_reset();
        (void)mcu_hal_stm32_clock_bind(SPI1, 8000000u);
        memset(&h, 0, sizeof(h));
        h.Instance = SPI1;
        h.Init.Mode = SPI_MODE_MASTER;
        h.Init.Direction = SPI_DIRECTION_2LINES;
        h.Init.DataSize = SPI_DATASIZE_8BIT;
        h.Init.NSS = SPI_NSS_SOFT;
        h.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_8;
        DIFF_CHECK("MOCK-05a: STM32 SPI Init OK", HAL_SPI_Init(&h) == HAL_OK);
        mock_native.spi_transfer_status = MCU_HAL_ETIMEOUT;
        DIFF_CHECK("MOCK-05b: native timeout invalidates the STM32 handle",
            HAL_SPI_Transmit(&h, &byte, 1u, 10u) == HAL_TIMEOUT &&
            !h.CompatOpen);
        mock_native.spi_transfer_status = MCU_HAL_OK;
        const unsigned calls_after_timeout = mock_native.spi_transfer_calls;
        DIFF_CHECK("MOCK-05c: STM32 blocks retry until reopen",
            HAL_SPI_Transmit(&h, &byte, 1u, 10u) == HAL_ERROR &&
            mock_native.spi_transfer_calls == calls_after_timeout);
        const mcu_hal_spi_transfer_t tx = { .tx = &byte, .length = 1u };
        DIFF_CHECK("MOCK-05d: raw mock still allows retry without reopen",
            mcu_hal_spi_transfer(0u, &tx) == MCU_HAL_OK);
        DIFF_CHECK("MOCK-05e: explicit STM32 reinit restores traffic",
            HAL_SPI_Init(&h) == HAL_OK &&
            HAL_SPI_Transmit(&h, &byte, 1u, 10u) == HAL_OK);
    }

    /* --------------------------------------------------------------------- */
    /* MOCK-06: CMSIS I2C 129B write fails in mock_native.c, not compat      */
    /* --------------------------------------------------------------------- */
    {
        const mcu_hal_cmsis_i2c_binding_t bind = { 0u, 20u };
        fixture_reset();
        (void)mcu_hal_cmsis_i2c0_bind(&bind);
        (void)Driver_I2C0.Initialize(NULL);
        (void)Driver_I2C0.PowerControl(ARM_POWER_FULL);
        DIFF_CHECK("MOCK-06: CMSIS 129B I2C TX rejected by mock_native.c (not compat)",
            Driver_I2C0.MasterTransmit(0x50u, big_buf, 129u, false) == ARM_DRIVER_ERROR_PARAMETER &&
            mcu_hal_cmsis_last_status() == MCU_HAL_EINVAL &&
            mock_native.i2c_transfer_calls == 0u);
    }

    printf("G06 Mock-vs-Impl Differential Oracle: passed=%u failed=%u\n",
           s_passed, s_failed);
    return s_failed == 0u ? 0 : 1;
}

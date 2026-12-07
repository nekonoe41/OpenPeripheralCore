/* SPDX-License-Identifier: Apache-2.0
 * OpenPeripheralCore G06 Independent Specification Oracle
 * Minimal Failing Vectors: reproducible contract-vs-implementation discrepancies
 * observed on base SHA 6b85fc881be6e0ef342c7c45079e2e3eb599ad07 without modifying
 * compat/, include/, src/, or tests/.
 *
 * Exit code: 0 if all contract assertions pass (i.e. discrepancies fixed),
 *            1 if one or more minimal failing vectors fail against public contracts.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "stm32f4xx_hal.h"
#include "mcu_hal_cmsis_driver.h"
#include "mcu_hal/time.h"
#include "oracle_native.h"

static unsigned s_total;
static unsigned s_failing;

static void report_vector(
    const char *id,
    bool contract_satisfied,
    const char *expected_desc,
    const char *actual_desc)
{
    ++s_total;
    if (contract_satisfied) {
        printf("[PASS-VECTOR] %s\n", id);
    } else {
        ++s_failing;
        printf("[FAIL-VECTOR] %s | expected: %s | actual: %s\n",
               id, expected_desc, actual_desc);
    }
}

static void fixture_reset(void)
{
    g06_oracle_reset();
    g06_oracle_bind_default_time();
    mcu_hal_cmsis_reset();
    (void)HAL_Init();
}

static void init_valid_spi(SPI_HandleTypeDef *h)
{
    memset(h, 0, sizeof(*h));
    h->Instance = SPI1;
    h->Init.Mode = SPI_MODE_MASTER;
    h->Init.Direction = SPI_DIRECTION_2LINES;
    h->Init.DataSize = SPI_DATASIZE_8BIT;
    h->Init.CLKPolarity = SPI_POLARITY_LOW;
    h->Init.CLKPhase = SPI_PHASE_1EDGE;
    h->Init.NSS = SPI_NSS_SOFT;
    h->Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_8;
    h->Init.FirstBit = SPI_FIRSTBIT_MSB;
    h->Init.TIMode = SPI_TIMODE_DISABLE;
    h->Init.CRCCalculation = SPI_CRCCALCULATION_DISABLE;
}

static void init_valid_i2c(I2C_HandleTypeDef *h)
{
    memset(h, 0, sizeof(*h));
    h->Instance = I2C1;
    h->Init.ClockSpeed = UINT32_C(400000);
    h->Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
    h->Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    h->Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    h->Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
}

int main(void)
{
    /* FV-STM32-01: HAL_SPI_Init(NULL) should report MCU_HAL_EINVAL, not MCU_HAL_ENOTSUP */
    {
        HAL_StatusTypeDef st;
        mcu_hal_status_t native_st;
        fixture_reset();
        st = HAL_SPI_Init(NULL);
        native_st = mcu_hal_stm32_last_status();
        report_vector(
            "FV-STM32-01",
            st == HAL_ERROR && native_st == MCU_HAL_EINVAL,
            "HAL_ERROR + MCU_HAL_EINVAL (-1)",
            native_st == MCU_HAL_ENOTSUP ? "HAL_ERROR + MCU_HAL_ENOTSUP (-7)" : "other");
    }

    /* FV-STM32-02: HAL_SPI_TransmitReceive(h, NULL, rx, 2, 10) must reject half-NULL */
    {
        SPI_HandleTypeDef h;
        uint8_t rx[2] = { 0u, 0u };
        HAL_StatusTypeDef st;
        fixture_reset();
        (void)mcu_hal_stm32_clock_bind(SPI1, 8000000u);
        init_valid_spi(&h);
        (void)HAL_SPI_Init(&h);
        st = HAL_SPI_TransmitReceive(&h, NULL, rx, 2u, 10u);
        report_vector(
            "FV-STM32-02",
            st == HAL_ERROR && mcu_hal_stm32_last_status() == MCU_HAL_EINVAL &&
            g06_oracle.spi_transfer_calls == 0u,
            "HAL_ERROR + MCU_HAL_EINVAL, 0 native transfers",
            st == HAL_OK ? "HAL_OK (silently executed RX-only transfer)" : "other");
    }

    /* FV-STM32-03: After SPI ETIMEOUT, HAL_CONTRACT.md requires close & reopen before retry */
    {
        SPI_HandleTypeDef h;
        uint8_t tx[2] = { 0x11u, 0x22u };
        HAL_StatusTypeDef st1, st2;
        fixture_reset();
        (void)mcu_hal_stm32_clock_bind(SPI1, 8000000u);
        init_valid_spi(&h);
        (void)HAL_SPI_Init(&h);
        g06_oracle.spi_transfer_status = MCU_HAL_ETIMEOUT;
        st1 = HAL_SPI_Transmit(&h, tx, 2u, 10u);
        g06_oracle.spi_transfer_status = MCU_HAL_OK;
        /* Contract: backend closed instance on timeout; compat should clear CompatOpen */
        st2 = HAL_SPI_Transmit(&h, tx, 2u, 10u);
        report_vector(
            "FV-STM32-03",
            st1 == HAL_TIMEOUT && !h.CompatOpen &&
            st2 == HAL_ERROR && g06_oracle.spi_transfer_calls == 1u,
            "CompatOpen==false after ETIMEOUT; retry blocked before native call",
            (h.CompatOpen && g06_oracle.spi_transfer_calls == 2u &&
             mcu_hal_stm32_last_status() == MCU_HAL_ESTATE) ?
            "CompatOpen stayed true; retry called closed native backend -> MCU_HAL_ESTATE" : "other");
    }

    /* FV-STM32-04: HAL_I2C_Init(NULL) should report MCU_HAL_EINVAL, not MCU_HAL_ENOTSUP */
    {
        HAL_StatusTypeDef st;
        mcu_hal_status_t native_st;
        fixture_reset();
        st = HAL_I2C_Init(NULL);
        native_st = mcu_hal_stm32_last_status();
        report_vector(
            "FV-STM32-04",
            st == HAL_ERROR && native_st == MCU_HAL_EINVAL,
            "HAL_ERROR + MCU_HAL_EINVAL (-1)",
            native_st == MCU_HAL_ENOTSUP ? "HAL_ERROR + MCU_HAL_ENOTSUP (-7)" : "other");
    }

    /* FV-STM32-05: HAL_I2C_Master_Transmit with reserved/GC address 0x00 must be rejected at compat edge */
    {
        const mcu_hal_stm32_i2c_binding_t bind = { 0u, 400000u, 20u };
        I2C_HandleTypeDef h;
        uint8_t data = 0x42u;
        HAL_StatusTypeDef st;
        fixture_reset();
        (void)mcu_hal_stm32_i2c_bind(I2C1, &bind);
        init_valid_i2c(&h);
        (void)HAL_I2C_Init(&h);
        /* Disable native 7-bit check to test whether compat edge itself rejects 0x00 */
        g06_oracle.enforce_i2c_7bit_range = false;
        st = HAL_I2C_Master_Transmit(&h, 0x00u, &data, 1u, 10u);
        report_vector(
            "FV-STM32-05",
            st == HAL_ERROR && g06_oracle.i2c_transfer_calls == 0u,
            "HAL_ERROR + MCU_HAL_EINVAL at compat edge, 0 native calls",
            (st == HAL_OK && g06_oracle.i2c_transfer_calls == 1u) ?
            "Passed through to native mcu_hal_i2c_transfer with address=0x00" : "other");
    }

    /* FV-STM32-06: HAL_GPIO_Init on PERIPHERAL pin with AF_PP + GPIO_PULLDOWN must not return OK */
    {
        GPIO_InitTypeDef init;
        fixture_reset();
        (void)mcu_hal_stm32_gpio_bind(GPIOA, GPIO_PIN_1, 0x11u, MCU_HAL_STM32_GPIO_PERIPHERAL);
        memset(&init, 0, sizeof(init));
        init.Pin = GPIO_PIN_1;
        init.Mode = GPIO_MODE_AF_PP;
        init.Pull = GPIO_PULLDOWN;
        HAL_GPIO_Init(GPIOA, &init);
        report_vector(
            "FV-STM32-06",
            mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP,
            "MCU_HAL_ENOTSUP (-7) for unsupported GPIO_PULLDOWN",
            mcu_hal_stm32_last_status() == MCU_HAL_OK ?
            "MCU_HAL_OK (0) — Pull field ignored for PERIPHERAL pins" : "other");
    }

    /* FV-STM32-07: HAL_SPI_Init with source_clock_hz < prescaler truncates frequency_hz to 0 */
    {
        SPI_HandleTypeDef h;
        HAL_StatusTypeDef st;
        fixture_reset();
        (void)mcu_hal_stm32_clock_bind(SPI1, 100u);
        init_valid_spi(&h);
        h.Init.BaudRatePrescaler = SPI_BAUDRATEPRESCALER_256;
        /* Disable native nonzero check to observe whether compat edge rejects 0 Hz */
        g06_oracle.enforce_spi_nonzero_freq = false;
        st = HAL_SPI_Init(&h);
        report_vector(
            "FV-STM32-07",
            st == HAL_ERROR && g06_oracle.spi_open_calls == 0u,
            "HAL_ERROR at compat edge (frequency_hz==0 rejected before native open)",
            (st == HAL_OK && g06_oracle.last_spi_config.frequency_hz == 0u) ?
            "HAL_OK with frequency_hz=0 passed to mcu_hal_spi_open" : "other");
    }

    /* FV-CMSIS-01: Driver_I2C0.MasterTransmit(..., xfer_pending=true) succeeds while uninitialized/unpowered */
    {
        uint8_t reg = 0x10u;
        int32_t rc;
        fixture_reset();
        rc = Driver_I2C0.MasterTransmit(0x50u, &reg, 1u, true);
        report_vector(
            "FV-CMSIS-01",
            rc != ARM_DRIVER_OK,
            "ARM_DRIVER_ERROR (MCU_HAL_ESTATE) when uninitialized/unpowered",
            rc == ARM_DRIVER_OK ? "ARM_DRIVER_OK (staged pending TX while unpowered)" : "other");
    }

    /* FV-CMSIS-02: Driver_I2C0 10-bit/GC address returns PARAMETER instead of UNSUPPORTED per profile */
    {
        const mcu_hal_cmsis_i2c_binding_t bind = { 0u, 20u };
        uint8_t byte = 0x01u;
        int32_t rc;
        fixture_reset();
        (void)mcu_hal_cmsis_i2c0_bind(&bind);
        (void)Driver_I2C0.Initialize(NULL);
        (void)Driver_I2C0.PowerControl(ARM_POWER_FULL);
        rc = Driver_I2C0.MasterTransmit(ARM_I2C_ADDRESS_10BIT | 0x50u, &byte, 1u, false);
        report_vector(
            "FV-CMSIS-02",
            rc == ARM_DRIVER_ERROR_UNSUPPORTED,
            "ARM_DRIVER_ERROR_UNSUPPORTED (-4) per CMSIS_DRIVER_PROFILE.md",
            rc == ARM_DRIVER_ERROR_PARAMETER ?
            "ARM_DRIVER_ERROR_PARAMETER (-5) / MCU_HAL_EINVAL" : "other");
    }

    /* FV-CMSIS-03: Driver_GPIO0.SetDirection/SetOutputMode invalid enum returns ERROR_PIN instead of PARAMETER */
    {
        int32_t rc_dir, rc_mode;
        fixture_reset();
        (void)Driver_GPIO0.Setup(0x0001u, NULL);
        rc_dir = Driver_GPIO0.SetDirection(0x0001u, (ARM_GPIO_DIRECTION)99);
        rc_mode = Driver_GPIO0.SetOutputMode(0x0001u, (ARM_GPIO_OUTPUT_MODE)99);
        report_vector(
            "FV-CMSIS-03",
            rc_dir == ARM_DRIVER_ERROR_PARAMETER && rc_mode == ARM_DRIVER_ERROR_PARAMETER,
            "ARM_DRIVER_ERROR_PARAMETER (-5) for invalid direction/mode on valid pin",
            (rc_dir == ARM_GPIO_ERROR_PIN && rc_mode == ARM_GPIO_ERROR_PIN) ?
            "ARM_GPIO_ERROR_PIN (-7) despite valid pin" : "other");
    }

    /* FV-CMSIS-04: Rejected SetPullResistor(PULL_DOWN) leaks GPIO slots until slot exhaustion */
    {
        uint32_t i;
        int32_t rc_valid;
        fixture_reset();
        for (i = 0u; i < MCU_HAL_CMSIS_GPIO_SLOTS; ++i) {
            (void)Driver_GPIO0.SetPullResistor(0x0100u + i, ARM_GPIO_PULL_DOWN);
        }
        rc_valid = Driver_GPIO0.Setup(0x0200u, NULL);
        report_vector(
            "FV-CMSIS-04",
            rc_valid == ARM_DRIVER_OK,
            "ARM_DRIVER_OK (rejected PULL_DOWN calls must not consume GPIO slots)",
            rc_valid == ARM_GPIO_ERROR_PIN ?
            "ARM_GPIO_ERROR_PIN (-7) — 16 rejected calls exhausted all GPIO slots" : "other");
    }

    /* FV-CMSIS-05: Failed Driver_SPI0.Control reconfiguration mutates state & leaves configured=true, opened=false */
    {
        const mcu_hal_cmsis_spi_binding_t bind = { 0u, 20u, NULL, NULL };
        const uint32_t base_ctrl =
            ARM_SPI_MODE_MASTER | ARM_SPI_CPOL0_CPHA0 |
            ARM_SPI_DATA_BITS(8) | ARM_SPI_MSB_LSB | ARM_SPI_SS_MASTER_UNUSED;
        int32_t rc_fail, speed_after, rc_tx;
        uint8_t byte = 0xAAu;
        fixture_reset();
        (void)mcu_hal_cmsis_spi0_bind(&bind);
        (void)Driver_SPI0.Initialize(NULL);
        (void)Driver_SPI0.PowerControl(ARM_POWER_FULL);
        (void)Driver_SPI0.Control(base_ctrl, 1000000u);
        g06_oracle.spi_reject_lsb_first = true;
        rc_fail = Driver_SPI0.Control(
            (base_ctrl & ~ARM_SPI_BIT_ORDER_Msk) | ARM_SPI_LSB_MSB, 2000000u);
        speed_after = Driver_SPI0.Control(ARM_SPI_GET_BUS_SPEED, 0u);
        rc_tx = Driver_SPI0.Send(&byte, 1u);
        report_vector(
            "FV-CMSIS-05",
            rc_fail == ARM_SPI_ERROR_BIT_ORDER &&
            (speed_after == ARM_DRIVER_ERROR || (speed_after == 1000000 && rc_tx == ARM_DRIVER_OK)),
            "Atomic failure: either previous 1MHz config stays open OR configured=false (GET_BUS_SPEED fails)",
            (speed_after == 2000000 && rc_tx == ARM_DRIVER_ERROR) ?
            "Split state: GET_BUS_SPEED returns mutated 2000000 while Send fails with ESTATE" : "other");
    }

    printf("G06 Minimal Failing Vectors summary: total=%u failing=%u\n",
           s_total, s_failing);
    return s_failing == 0u ? 0 : 1;
}

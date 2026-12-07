/* SPDX-License-Identifier: Apache-2.0
 * OpenPeripheralCore G06 Independent Specification Oracle
 * CMSIS-Driver compatibility layer: SPI / I2C / GPIO fail-closed & error precedence suite.
 * Linked against independent strict oracle_native.c (not tests/compat/mock_native.c).
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "mcu_hal_cmsis_driver.h"
#include "mcu_hal/time.h"
#include "oracle_native.h"

static unsigned s_passed;
static unsigned s_failed;
static uint32_t s_spi_events;
static uint32_t s_i2c_events;
static unsigned s_ss_calls;
static bool s_ss_asserted;
static mcu_hal_status_t s_ss_status;

#define ORACLE_CHECK(id, cond)                                                \
    do {                                                                      \
        if (cond) {                                                           \
            ++s_passed;                                                       \
        } else {                                                              \
            ++s_failed;                                                       \
            fprintf(stderr, "[FAIL] %s (%s:%d): %s\n",                        \
                    (id), __FILE__, __LINE__, #cond);                         \
        }                                                                     \
    } while (0)

static void spi_cb(uint32_t event) { s_spi_events |= event; }
static void i2c_cb(uint32_t event) { s_i2c_events |= event; }

static mcu_hal_status_t ss_cb(bool asserted, void *ctx)
{
    (void)ctx;
    ++s_ss_calls;
    if (s_ss_status == MCU_HAL_OK) {
        s_ss_asserted = asserted;
    }
    return s_ss_status;
}

static void fixture_reset(void)
{
    g06_oracle_reset();
    g06_oracle_bind_default_time();
    mcu_hal_cmsis_reset();
    s_spi_events = 0u;
    s_i2c_events = 0u;
    s_ss_calls = 0u;
    s_ss_asserted = false;
    s_ss_status = MCU_HAL_OK;
}

/* ========================================================================= */
/* 1. CMSIS SPI Fail-Closed & Error Precedence                               */
/* ========================================================================= */

static void test_cmsis_spi_fail_closed_and_precedence(void)
{
    const mcu_hal_cmsis_spi_binding_t bad_timeout = { 0u, 0u, ss_cb, NULL };
    const mcu_hal_cmsis_spi_binding_t bind_no_ss = { 0u, 20u, NULL, NULL };
    const mcu_hal_cmsis_spi_binding_t bind_ss = { 0u, 20u, ss_cb, NULL };
    const uint32_t valid_ctrl =
        ARM_SPI_MODE_MASTER | ARM_SPI_CPOL0_CPHA0 |
        ARM_SPI_DATA_BITS(8) | ARM_SPI_MSB_LSB | ARM_SPI_SS_MASTER_SW;
    uint8_t tx[4] = { 1u, 2u, 3u, 4u };
    uint8_t rx[4] = { 0u };

    fixture_reset();

    /* Bind checks */
    ORACLE_CHECK("CMSIS-SPI-FC-01: bind NULL/timeout=0 -> EINVAL",
        mcu_hal_cmsis_spi0_bind(NULL) == MCU_HAL_EINVAL &&
        mcu_hal_cmsis_spi0_bind(&bad_timeout) == MCU_HAL_EINVAL);

    /* PowerControl before Initialize: ESTATE wins over ARM_POWER_LOW (ENOTSUP) */
    ORACLE_CHECK("CMSIS-SPI-PR-01: PowerControl(LOW) before Init -> ERROR/ESTATE",
        Driver_SPI0.PowerControl(ARM_POWER_LOW) == ARM_DRIVER_ERROR &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ESTATE);

    /* Initialize then PowerControl(FULL) without bind -> ESTATE */
    ORACLE_CHECK("CMSIS-SPI-FC-02: Initialize -> OK",
        Driver_SPI0.Initialize(spi_cb) == ARM_DRIVER_OK);
    ORACLE_CHECK("CMSIS-SPI-FC-03: PowerControl(FULL) unbound -> ERROR/ESTATE",
        Driver_SPI0.PowerControl(ARM_POWER_FULL) == ARM_DRIVER_ERROR &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ESTATE);
    ORACLE_CHECK("CMSIS-SPI-FC-04: PowerControl(LOW) after Init -> UNSUPPORTED",
        Driver_SPI0.PowerControl(ARM_POWER_LOW) == ARM_DRIVER_ERROR_UNSUPPORTED &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ENOTSUP);

    /* Precedence in spi_configure: MODE > speed==0 > bits > format > SS > ESTATE */
    ORACLE_CHECK("CMSIS-SPI-PR-02: SLAVE + speed=0 + 16bit + TI_SSI + HW_SS -> ERROR_MODE",
        Driver_SPI0.Control(
            ARM_SPI_MODE_SLAVE | ARM_SPI_TI_SSI | ARM_SPI_DATA_BITS(16) |
            ARM_SPI_SS_MASTER_HW_OUTPUT, 0u) == ARM_SPI_ERROR_MODE &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ENOTSUP);

    ORACLE_CHECK("CMSIS-SPI-PR-03: MASTER + speed=0 + 16bit + TI_SSI -> ERROR_PARAMETER",
        Driver_SPI0.Control(
            ARM_SPI_MODE_MASTER | ARM_SPI_TI_SSI | ARM_SPI_DATA_BITS(16) |
            ARM_SPI_SS_MASTER_HW_OUTPUT, 0u) == ARM_DRIVER_ERROR_PARAMETER &&
        mcu_hal_cmsis_last_status() == MCU_HAL_EINVAL);

    ORACLE_CHECK("CMSIS-SPI-PR-04: MASTER + speed>0 + 16bit + TI_SSI -> ERROR_DATA_BITS",
        Driver_SPI0.Control(
            ARM_SPI_MODE_MASTER | ARM_SPI_TI_SSI | ARM_SPI_DATA_BITS(16) |
            ARM_SPI_SS_MASTER_HW_OUTPUT, 1000000u) == ARM_SPI_ERROR_DATA_BITS &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ENOTSUP);

    ORACLE_CHECK("CMSIS-SPI-PR-05: MASTER + 8bit + TI_SSI + HW_SS -> ERROR_FRAME_FORMAT",
        Driver_SPI0.Control(
            ARM_SPI_MODE_MASTER | ARM_SPI_TI_SSI | ARM_SPI_DATA_BITS(8) |
            ARM_SPI_SS_MASTER_HW_OUTPUT, 1000000u) == ARM_SPI_ERROR_FRAME_FORMAT &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ENOTSUP);

    ORACLE_CHECK("CMSIS-SPI-PR-06: MASTER + 8bit + MODE0 + HW_SS (unpowered) -> ERROR_SS_MODE",
        Driver_SPI0.Control(
            ARM_SPI_MODE_MASTER | ARM_SPI_CPOL0_CPHA0 | ARM_SPI_DATA_BITS(8) |
            ARM_SPI_SS_MASTER_HW_OUTPUT, 1000000u) == ARM_SPI_ERROR_SS_MODE &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ENOTSUP);

    ORACLE_CHECK("CMSIS-SPI-PR-07: MASTER + valid flags (unpowered) -> ERROR/ESTATE",
        Driver_SPI0.Control(
            ARM_SPI_MODE_MASTER | ARM_SPI_CPOL0_CPHA0 | ARM_SPI_DATA_BITS(8) |
            ARM_SPI_SS_MASTER_UNUSED, 1000000u) == ARM_DRIVER_ERROR &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ESTATE);

    /* SW SS without callback fails closed */
    ORACLE_CHECK("CMSIS-SPI-FC-05: bind without SS callback",
        mcu_hal_cmsis_spi0_bind(&bind_no_ss) == MCU_HAL_OK &&
        Driver_SPI0.PowerControl(ARM_POWER_FULL) == ARM_DRIVER_OK);
    ORACLE_CHECK("CMSIS-SPI-FC-06: SS_MASTER_SW without set_ss -> ERROR_SS_MODE",
        Driver_SPI0.Control(valid_ctrl, 1000000u) == ARM_SPI_ERROR_SS_MODE &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ENOTSUP);

    /* CONTROL_SS precedence: !software_ss wins over invalid arg */
    ORACLE_CHECK("CMSIS-SPI-PR-08: CONTROL_SS when !software_ss + bad arg -> ERROR_SS_MODE",
        Driver_SPI0.Control(ARM_SPI_CONTROL_SS, 99u) == ARM_SPI_ERROR_SS_MODE &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ENOTSUP);

    /* Rebind with SS callback and configure */
    ORACLE_CHECK("CMSIS-SPI-FC-07: bind with SS callback & configure",
        mcu_hal_cmsis_spi0_bind(&bind_ss) == MCU_HAL_OK &&
        Driver_SPI0.Control(valid_ctrl, 1000000u) == ARM_DRIVER_OK);

    /* Rebind while opened -> EBUSY */
    ORACLE_CHECK("CMSIS-SPI-FC-08: rebind while opened -> EBUSY",
        mcu_hal_cmsis_spi0_bind(&bind_ss) == MCU_HAL_EBUSY);

    /* CONTROL_SS with invalid arg when software_ss enabled -> PARAMETER */
    ORACLE_CHECK("CMSIS-SPI-FC-09: CONTROL_SS bad arg -> PARAMETER/EINVAL",
        Driver_SPI0.Control(ARM_SPI_CONTROL_SS, 2u) == ARM_DRIVER_ERROR_PARAMETER &&
        mcu_hal_cmsis_last_status() == MCU_HAL_EINVAL);

    /* Unknown Control opcode -> UNSUPPORTED */
    ORACLE_CHECK("CMSIS-SPI-FC-10: unknown Control op -> UNSUPPORTED",
        Driver_SPI0.Control(0x7Fu, 0u) == ARM_DRIVER_ERROR_UNSUPPORTED &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ENOTSUP);

    /* Send/Receive/Transfer NULL and count=0 */
    ORACLE_CHECK("CMSIS-SPI-FC-11: Send/Receive/Transfer NULL -> PARAMETER",
        Driver_SPI0.Send(NULL, 2u) == ARM_DRIVER_ERROR_PARAMETER &&
        Driver_SPI0.Receive(NULL, 2u) == ARM_DRIVER_ERROR_PARAMETER &&
        Driver_SPI0.Transfer(NULL, rx, 2u) == ARM_DRIVER_ERROR_PARAMETER &&
        Driver_SPI0.Transfer(tx, NULL, 2u) == ARM_DRIVER_ERROR_PARAMETER &&
        Driver_SPI0.Send(tx, 0u) == ARM_DRIVER_ERROR_PARAMETER);

    /* Send NULL when unconfigured: EINVAL wins over ESTATE */
    ORACLE_CHECK("CMSIS-SPI-PR-09: MODE_INACTIVE closes SPI",
        Driver_SPI0.Control(ARM_SPI_MODE_INACTIVE, 0u) == ARM_DRIVER_OK);
    ORACLE_CHECK("CMSIS-SPI-PR-10: Send(NULL, 0) while closed -> PARAMETER (EINVAL > ESTATE)",
        Driver_SPI0.Send(NULL, 0u) == ARM_DRIVER_ERROR_PARAMETER &&
        mcu_hal_cmsis_last_status() == MCU_HAL_EINVAL);
    ORACLE_CHECK("CMSIS-SPI-PR-11: Send(valid, 2) while closed -> ERROR (ESTATE)",
        Driver_SPI0.Send(tx, 2u) == ARM_DRIVER_ERROR &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ESTATE);
    ORACLE_CHECK("CMSIS-SPI-FC-12: Zero native transfers on all rejected calls",
        g06_oracle.spi_transfer_calls == 0u);

    /* Native EIO -> ARM_SPI_EVENT_DATA_LOST + status.data_lost */
    ORACLE_CHECK("CMSIS-SPI-FC-13: Re-configure and inject EIO",
        Driver_SPI0.Control(valid_ctrl, 1000000u) == ARM_DRIVER_OK);
    g06_oracle.spi_transfer_status = MCU_HAL_EIO;
    s_spi_events = 0u;
    ORACLE_CHECK("CMSIS-SPI-FC-14: Native EIO sets data_lost and fires DATA_LOST event",
        Driver_SPI0.Transfer(tx, rx, 2u) == ARM_DRIVER_ERROR &&
        Driver_SPI0.GetStatus().data_lost == 1u &&
        (s_spi_events & ARM_SPI_EVENT_DATA_LOST) != 0u);
}

/* ========================================================================= */
/* 2. CMSIS I2C Fail-Closed & Error Precedence                               */
/* ========================================================================= */

static void test_cmsis_i2c_fail_closed_and_precedence(void)
{
    const mcu_hal_cmsis_i2c_binding_t bad_bind = { 0u, 0u };
    const mcu_hal_cmsis_i2c_binding_t bind = { 0u, 20u };
    uint8_t buf[40] = { 0x10u, 0x20u };

    fixture_reset();

    ORACLE_CHECK("CMSIS-I2C-FC-01: bind NULL/timeout=0 -> EINVAL",
        mcu_hal_cmsis_i2c0_bind(NULL) == MCU_HAL_EINVAL &&
        mcu_hal_cmsis_i2c0_bind(&bad_bind) == MCU_HAL_EINVAL);

    /* Uninitialized PowerControl(LOW) -> ESTATE wins over ENOTSUP */
    ORACLE_CHECK("CMSIS-I2C-PR-01: PowerControl(LOW) before Init -> ERROR/ESTATE",
        Driver_I2C0.PowerControl(ARM_POWER_LOW) == ARM_DRIVER_ERROR &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ESTATE);

    /* Slave ops & unsupported Control opcodes fail closed */
    ORACLE_CHECK("CMSIS-I2C-FC-02: SlaveTransmit/SlaveReceive -> UNSUPPORTED",
        Driver_I2C0.SlaveTransmit(buf, 2u) == ARM_DRIVER_ERROR_UNSUPPORTED &&
        Driver_I2C0.SlaveReceive(buf, 2u) == ARM_DRIVER_ERROR_UNSUPPORTED);
    ORACLE_CHECK("CMSIS-I2C-FC-03: OWN_ADDRESS / BUS_CLEAR / FAST_PLUS / HIGH -> UNSUPPORTED",
        Driver_I2C0.Control(ARM_I2C_OWN_ADDRESS, 0x50u) == ARM_DRIVER_ERROR_UNSUPPORTED &&
        Driver_I2C0.Control(ARM_I2C_BUS_CLEAR, 0u) == ARM_DRIVER_ERROR_UNSUPPORTED &&
        Driver_I2C0.Control(ARM_I2C_BUS_SPEED, ARM_I2C_BUS_SPEED_FAST_PLUS) == ARM_DRIVER_ERROR_UNSUPPORTED &&
        Driver_I2C0.Control(ARM_I2C_BUS_SPEED, ARM_I2C_BUS_SPEED_HIGH) == ARM_DRIVER_ERROR_UNSUPPORTED);

    /* Bind, Init, PowerOn */
    ORACLE_CHECK("CMSIS-I2C-FC-04: bind + Init + PowerControl(FULL)",
        mcu_hal_cmsis_i2c0_bind(&bind) == MCU_HAL_OK &&
        Driver_I2C0.Initialize(i2c_cb) == ARM_DRIVER_OK &&
        Driver_I2C0.PowerControl(ARM_POWER_FULL) == ARM_DRIVER_OK);

    /* Reserved 7-bit addresses 0x00..0x07 and 0x78..0x7F rejected */
    ORACLE_CHECK("CMSIS-I2C-FC-05: Reserved 7-bit addresses rejected -> PARAMETER",
        Driver_I2C0.MasterTransmit(0x00u, buf, 1u, false) == ARM_DRIVER_ERROR_PARAMETER &&
        Driver_I2C0.MasterTransmit(0x07u, buf, 1u, false) == ARM_DRIVER_ERROR_PARAMETER &&
        Driver_I2C0.MasterTransmit(0x78u, buf, 1u, false) == ARM_DRIVER_ERROR_PARAMETER &&
        Driver_I2C0.MasterTransmit(0x7Fu, buf, 1u, false) == ARM_DRIVER_ERROR_PARAMETER);

    /* MasterReceive with xfer_pending=true -> UNSUPPORTED */
    ORACLE_CHECK("CMSIS-I2C-FC-06: MasterReceive xfer_pending=true -> UNSUPPORTED",
        Driver_I2C0.MasterReceive(0x50u, buf, 2u, true) == ARM_DRIVER_ERROR_UNSUPPORTED &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ENOTSUP);

    /* Precedence in MasterReceive: invalid param (NULL/0/bad addr) > xfer_pending (ENOTSUP) */
    ORACLE_CHECK("CMSIS-I2C-PR-02: MasterReceive NULL + pending=true -> PARAMETER (EINVAL > ENOTSUP)",
        Driver_I2C0.MasterReceive(0x50u, NULL, 2u, true) == ARM_DRIVER_ERROR_PARAMETER &&
        mcu_hal_cmsis_last_status() == MCU_HAL_EINVAL);

    /* Pending staging + address mismatch -> BUSY; pending overflow -> PARAMETER/ERANGE */
    ORACLE_CHECK("CMSIS-I2C-FC-07: Stage 1 byte to 0x50",
        Driver_I2C0.MasterTransmit(0x50u, buf, 1u, true) == ARM_DRIVER_OK);
    ORACLE_CHECK("CMSIS-I2C-PR-03: MasterReceive pending=true + addr mismatch -> UNSUPPORTED (ENOTSUP > EBUSY)",
        Driver_I2C0.MasterReceive(0x51u, buf, 2u, true) == ARM_DRIVER_ERROR_UNSUPPORTED &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ENOTSUP);
    ORACLE_CHECK("CMSIS-I2C-FC-08: MasterReceive addr mismatch (pending=false) -> BUSY",
        Driver_I2C0.MasterReceive(0x51u, buf, 2u, false) == ARM_DRIVER_ERROR_BUSY &&
        mcu_hal_cmsis_last_status() == MCU_HAL_EBUSY);
    ORACLE_CHECK("CMSIS-I2C-FC-09: MasterTransmit pending overflow (>32) -> PARAMETER/ERANGE",
        Driver_I2C0.MasterTransmit(0x50u, buf, 32u, true) == ARM_DRIVER_ERROR_PARAMETER &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ERANGE);
    ORACLE_CHECK("CMSIS-I2C-FC-10: ABORT_TRANSFER clears staged pending",
        Driver_I2C0.Control(ARM_I2C_ABORT_TRANSFER, 0u) == ARM_DRIVER_OK);

    /* Native error event mapping */
    g06_oracle.i2c_transfer_status = MCU_HAL_ENACK;
    s_i2c_events = 0u;
    ORACLE_CHECK("CMSIS-I2C-FC-11: Native ENACK -> ADDRESS_NACK | INCOMPLETE",
        Driver_I2C0.MasterTransmit(0x50u, buf, 1u, false) == ARM_DRIVER_ERROR &&
        s_i2c_events == (ARM_I2C_EVENT_TRANSFER_INCOMPLETE | ARM_I2C_EVENT_ADDRESS_NACK));

    g06_oracle.i2c_transfer_status = MCU_HAL_ECOLLISION;
    s_i2c_events = 0u;
    ORACLE_CHECK("CMSIS-I2C-FC-12: Native ECOLLISION -> ARBITRATION_LOST | INCOMPLETE",
        Driver_I2C0.MasterTransmit(0x50u, buf, 1u, false) == ARM_DRIVER_ERROR &&
        Driver_I2C0.GetStatus().arbitration_lost == 1u &&
        s_i2c_events == (ARM_I2C_EVENT_TRANSFER_INCOMPLETE | ARM_I2C_EVENT_ARBITRATION_LOST));

    g06_oracle.i2c_transfer_status = MCU_HAL_EIO;
    s_i2c_events = 0u;
    ORACLE_CHECK("CMSIS-I2C-FC-13: Native EIO -> BUS_ERROR | INCOMPLETE",
        Driver_I2C0.MasterTransmit(0x50u, buf, 1u, false) == ARM_DRIVER_ERROR &&
        Driver_I2C0.GetStatus().bus_error == 1u &&
        s_i2c_events == (ARM_I2C_EVENT_TRANSFER_INCOMPLETE | ARM_I2C_EVENT_BUS_ERROR));
}

/* ========================================================================= */
/* 3. CMSIS GPIO Fail-Closed & Error Precedence                              */
/* ========================================================================= */

static void test_cmsis_gpio_fail_closed_and_precedence(void)
{
    const ARM_GPIO_Pin_t bad_pin = UINT32_C(0x10000);
    const ARM_GPIO_Pin_t pin = UINT32_C(0x0021);

    fixture_reset();

    /* Out-of-range pin (> UINT16_MAX) fails closed across all functions */
    ORACLE_CHECK("CMSIS-GPIO-FC-01: Setup pin>UINT16_MAX -> ERROR_PIN/EINVAL",
        Driver_GPIO0.Setup(bad_pin, NULL) == ARM_GPIO_ERROR_PIN &&
        mcu_hal_cmsis_last_status() == MCU_HAL_EINVAL);
    ORACLE_CHECK("CMSIS-GPIO-FC-02: SetDirection pin>UINT16_MAX -> ERROR_PIN",
        Driver_GPIO0.SetDirection(bad_pin, ARM_GPIO_OUTPUT) == ARM_GPIO_ERROR_PIN);
    ORACLE_CHECK("CMSIS-GPIO-FC-03: SetOutputMode pin>UINT16_MAX -> ERROR_PIN",
        Driver_GPIO0.SetOutputMode(bad_pin, ARM_GPIO_PUSH_PULL) == ARM_GPIO_ERROR_PIN);

    /* Precedence: bad pin (>UINT16_MAX) wins over PULL_DOWN (ENOTSUP) & trigger (ENOTSUP) */
    ORACLE_CHECK("CMSIS-GPIO-PR-01: SetPullResistor bad_pin + PULL_DOWN -> ERROR_PIN (EINVAL > ENOTSUP)",
        Driver_GPIO0.SetPullResistor(bad_pin, ARM_GPIO_PULL_DOWN) == ARM_GPIO_ERROR_PIN &&
        mcu_hal_cmsis_last_status() == MCU_HAL_EINVAL);
    ORACLE_CHECK("CMSIS-GPIO-PR-02: SetEventTrigger bad_pin + RISING -> ERROR_PIN (EINVAL > ENOTSUP)",
        Driver_GPIO0.SetEventTrigger(bad_pin, ARM_GPIO_TRIGGER_RISING_EDGE) == ARM_GPIO_ERROR_PIN &&
        mcu_hal_cmsis_last_status() == MCU_HAL_EINVAL);

    /* SetOutput / GetInput bad pin fail closed with 0 native calls */
    Driver_GPIO0.SetOutput(bad_pin, 1u);
    ORACLE_CHECK("CMSIS-GPIO-FC-04: SetOutput bad_pin -> last_status=EINVAL, 0 native calls",
        mcu_hal_cmsis_last_status() == MCU_HAL_EINVAL &&
        g06_oracle.gpio_write_calls == 0u);
    ORACLE_CHECK("CMSIS-GPIO-FC-05: GetInput bad_pin -> 0, last_status=EINVAL, 0 native calls",
        Driver_GPIO0.GetInput(bad_pin) == 0u &&
        mcu_hal_cmsis_last_status() == MCU_HAL_EINVAL &&
        g06_oracle.gpio_read_calls == 0u);

    /* Valid pin: PULL_DOWN -> UNSUPPORTED, invalid resistor -> PARAMETER, trigger != NONE -> UNSUPPORTED */
    ORACLE_CHECK("CMSIS-GPIO-FC-06: Setup valid pin -> OK",
        Driver_GPIO0.Setup(pin, NULL) == ARM_DRIVER_OK);
    ORACLE_CHECK("CMSIS-GPIO-FC-07: PULL_DOWN -> UNSUPPORTED/ENOTSUP",
        Driver_GPIO0.SetPullResistor(pin, ARM_GPIO_PULL_DOWN) == ARM_DRIVER_ERROR_UNSUPPORTED &&
        mcu_hal_cmsis_last_status() == MCU_HAL_ENOTSUP);
    ORACLE_CHECK("CMSIS-GPIO-FC-08: invalid resistor (99) -> PARAMETER/EINVAL",
        Driver_GPIO0.SetPullResistor(pin, (ARM_GPIO_PULL_RESISTOR)99) == ARM_DRIVER_ERROR_PARAMETER &&
        mcu_hal_cmsis_last_status() == MCU_HAL_EINVAL);
    ORACLE_CHECK("CMSIS-GPIO-FC-09: Event triggers != NONE -> UNSUPPORTED/ENOTSUP",
        Driver_GPIO0.SetEventTrigger(pin, ARM_GPIO_TRIGGER_RISING_EDGE) == ARM_DRIVER_ERROR_UNSUPPORTED &&
        Driver_GPIO0.SetEventTrigger(pin, ARM_GPIO_TRIGGER_FALLING_EDGE) == ARM_DRIVER_ERROR_UNSUPPORTED &&
        Driver_GPIO0.SetEventTrigger(pin, ARM_GPIO_TRIGGER_EITHER_EDGE) == ARM_DRIVER_ERROR_UNSUPPORTED &&
        Driver_GPIO0.SetEventTrigger(pin, ARM_GPIO_TRIGGER_NONE) == ARM_DRIVER_OK);

    /* Native GPIO error propagation through void/read APIs via mcu_hal_cmsis_last_status() */
    g06_oracle.gpio_write_status = MCU_HAL_EBUSY;
    Driver_GPIO0.SetOutput(pin, 1u);
    ORACLE_CHECK("CMSIS-GPIO-FC-10: SetOutput propagates native EBUSY via last_status",
        mcu_hal_cmsis_last_status() == MCU_HAL_EBUSY);
    g06_oracle.gpio_read_status = MCU_HAL_EIO;
    ORACLE_CHECK("CMSIS-GPIO-FC-11: GetInput propagates native EIO and returns 0",
        Driver_GPIO0.GetInput(pin) == 0u &&
        mcu_hal_cmsis_last_status() == MCU_HAL_EIO);
}

int main(void)
{
    test_cmsis_spi_fail_closed_and_precedence();
    test_cmsis_i2c_fail_closed_and_precedence();
    test_cmsis_gpio_fail_closed_and_precedence();

    printf("G06 CMSIS-Driver Oracle: passed=%u failed=%u\n", s_passed, s_failed);
    return s_failed == 0u ? 0 : 1;
}

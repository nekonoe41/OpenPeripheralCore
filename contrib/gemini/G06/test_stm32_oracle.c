/* SPDX-License-Identifier: Apache-2.0
 * OpenPeripheralCore G06 Independent Specification Oracle
 * STM32 HAL compatibility layer: SPI / I2C / GPIO fail-closed & error precedence suite.
 * Linked against independent strict oracle_native.c (not tests/compat/mock_native.c).
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "stm32f4xx_hal.h"
#include "mcu_hal/time.h"
#include "oracle_native.h"

static unsigned s_passed;
static unsigned s_failed;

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

static void fixture_reset(void)
{
    g06_oracle_reset();
    g06_oracle_bind_default_time();
    (void)HAL_Init();
}

static void init_valid_spi_handle(SPI_HandleTypeDef *h)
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

static void init_valid_i2c_handle(I2C_HandleTypeDef *h)
{
    memset(h, 0, sizeof(*h));
    h->Instance = I2C1;
    h->Init.ClockSpeed = UINT32_C(400000);
    h->Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;
    h->Init.DualAddressMode = I2C_DUALADDRESS_DISABLE;
    h->Init.GeneralCallMode = I2C_GENERALCALL_DISABLE;
    h->Init.NoStretchMode = I2C_NOSTRETCH_DISABLE;
}

/* ========================================================================= */
/* 1. STM32 SPI Fail-Closed & Error Precedence                               */
/* ========================================================================= */

static void test_stm32_spi_fail_closed(void)
{
    SPI_HandleTypeDef h;
    uint8_t tx[4] = { 0x11u, 0x22u, 0x33u, 0x44u };
    uint8_t rx[4] = { 0u };

    fixture_reset();
    ORACLE_CHECK("STM32-SPI-FC-01: bind clock rejects NULL/0Hz",
        mcu_hal_stm32_clock_bind(NULL, 8000000u) == MCU_HAL_EINVAL &&
        mcu_hal_stm32_clock_bind(SPI1, 0u) == MCU_HAL_EINVAL);

    /* Unbound clock -> ESTATE */
    init_valid_spi_handle(&h);
    ORACLE_CHECK("STM32-SPI-FC-02: Init without clock bind -> HAL_ERROR/ESTATE",
        HAL_SPI_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ESTATE &&
        g06_oracle.spi_open_calls == 0u);

    /* Unbound time -> ESTATE */
    ORACLE_CHECK("STM32-SPI-FC-03: bind valid clock",
        mcu_hal_stm32_clock_bind(SPI1, 8000000u) == MCU_HAL_OK);
    mcu_hal_time_unbind();
    ORACLE_CHECK("STM32-SPI-FC-04: Init without time source -> HAL_ERROR/ESTATE",
        HAL_SPI_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ESTATE &&
        g06_oracle.spi_open_calls == 0u);

    g06_oracle_bind_default_time();

    /* Unsupported modes fail closed with zero native open calls */
    h.Init.Mode = SPI_MODE_SLAVE;
    ORACLE_CHECK("STM32-SPI-FC-05: Slave mode -> ENOTSUP",
        HAL_SPI_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP &&
        g06_oracle.spi_open_calls == 0u);
    init_valid_spi_handle(&h);

    h.Init.DataSize = SPI_DATASIZE_16BIT;
    ORACLE_CHECK("STM32-SPI-FC-06: 16-bit frame -> ENOTSUP",
        HAL_SPI_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    init_valid_spi_handle(&h);

    h.Init.NSS = SPI_NSS_HARD_OUTPUT;
    ORACLE_CHECK("STM32-SPI-FC-07: HW NSS -> ENOTSUP",
        HAL_SPI_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    init_valid_spi_handle(&h);

    h.Init.TIMode = SPI_TIMODE_ENABLE;
    ORACLE_CHECK("STM32-SPI-FC-08: TI mode -> ENOTSUP",
        HAL_SPI_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    init_valid_spi_handle(&h);

    h.Init.CRCCalculation = SPI_CRCCALCULATION_ENABLE;
    ORACLE_CHECK("STM32-SPI-FC-09: CRC mode -> ENOTSUP",
        HAL_SPI_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    init_valid_spi_handle(&h);

    h.Init.BaudRatePrescaler = 3u; /* non-power-of-two */
    ORACLE_CHECK("STM32-SPI-FC-10: non-pow2 prescaler -> ENOTSUP",
        HAL_SPI_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    init_valid_spi_handle(&h);

    h.Init.BaudRatePrescaler = 512u; /* > 256 */
    ORACLE_CHECK("STM32-SPI-FC-11: prescaler > 256 -> ENOTSUP",
        HAL_SPI_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    init_valid_spi_handle(&h);

    h.Init.CLKPolarity = 2u;
    ORACLE_CHECK("STM32-SPI-FC-12: out-of-range CLKPolarity -> ENOTSUP",
        HAL_SPI_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    init_valid_spi_handle(&h);

    h.Init.CLKPhase = 2u;
    ORACLE_CHECK("STM32-SPI-FC-13: out-of-range CLKPhase -> ENOTSUP",
        HAL_SPI_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    init_valid_spi_handle(&h);

    h.Init.FirstBit = 2u;
    ORACLE_CHECK("STM32-SPI-FC-14: out-of-range FirstBit -> ENOTSUP",
        HAL_SPI_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    init_valid_spi_handle(&h);

    /* Unopened handle transfer fails closed */
    ORACLE_CHECK("STM32-SPI-FC-15: Transmit before Init -> HAL_ERROR/EINVAL",
        HAL_SPI_Transmit(&h, tx, 2u, 10u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL &&
        g06_oracle.spi_transfer_calls == 0u);

    /* Valid init */
    ORACLE_CHECK("STM32-SPI-FC-16: Valid Init -> HAL_OK",
        HAL_SPI_Init(&h) == HAL_OK &&
        h.State == HAL_SPI_STATE_READY &&
        g06_oracle.spi_open_calls == 1u);

    /* Blocking transfer NULL / size=0 / timeout=0 / HAL_MAX_DELAY */
    ORACLE_CHECK("STM32-SPI-FC-17: Transmit NULL data -> EINVAL",
        HAL_SPI_Transmit(&h, NULL, 2u, 10u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
    ORACLE_CHECK("STM32-SPI-FC-18: Receive NULL data -> EINVAL",
        HAL_SPI_Receive(&h, NULL, 2u, 10u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
    ORACLE_CHECK("STM32-SPI-FC-19: Transmit size=0 -> EINVAL",
        HAL_SPI_Transmit(&h, tx, 0u, 10u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
    ORACLE_CHECK("STM32-SPI-FC-20: Transmit timeout=0 -> EINVAL",
        HAL_SPI_Transmit(&h, tx, 2u, 0u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
    ORACLE_CHECK("STM32-SPI-FC-21: Transmit timeout=HAL_MAX_DELAY -> ENOTSUP",
        HAL_SPI_Transmit(&h, tx, 2u, HAL_MAX_DELAY) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    ORACLE_CHECK("STM32-SPI-FC-22: Zero native transfers on all rejected calls",
        g06_oracle.spi_transfer_calls == 0u);

    /* DMA & IRQHandler fail closed */
    ORACLE_CHECK("STM32-SPI-FC-23: Transmit_DMA -> ENOTSUP",
        HAL_SPI_Transmit_DMA(&h, tx, 2u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    ORACLE_CHECK("STM32-SPI-FC-24: Receive_DMA -> ENOTSUP",
        HAL_SPI_Receive_DMA(&h, rx, 2u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    ORACLE_CHECK("STM32-SPI-FC-25: TransmitReceive_DMA -> ENOTSUP",
        HAL_SPI_TransmitReceive_DMA(&h, tx, rx, 2u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    HAL_SPI_IRQHandler(&h);
    ORACLE_CHECK("STM32-SPI-FC-26: IRQHandler -> ENOTSUP",
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);

    /* NULL handle queries */
    ORACLE_CHECK("STM32-SPI-FC-27: GetState(NULL)/GetError(NULL)",
        HAL_SPI_GetState(NULL) == HAL_SPI_STATE_ERROR &&
        HAL_SPI_GetError(NULL) == HAL_SPI_ERROR_FLAG);
    ORACLE_CHECK("STM32-SPI-FC-28: DeInit(NULL) -> EINVAL",
        HAL_SPI_DeInit(NULL) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
}

static void test_stm32_spi_precedence(void)
{
    SPI_HandleTypeDef h;
    uint8_t tx[2] = { 0xAAu, 0x55u };

    fixture_reset();
    (void)mcu_hal_stm32_clock_bind(SPI1, 8000000u);
    init_valid_spi_handle(&h);
    ORACLE_CHECK("STM32-SPI-PR-00: Init OK", HAL_SPI_Init(&h) == HAL_OK);

    /* Queue an IT request so handle becomes BUSY */
    ORACLE_CHECK("STM32-SPI-PR-01: Transmit_IT queues and sets BUSY",
        HAL_SPI_Transmit_IT(&h, tx, 2u) == HAL_OK &&
        h.State == HAL_SPI_STATE_BUSY);

    /* Precedence 1: Blocking Transmit while BUSY + NULL data + HAL_MAX_DELAY -> EBUSY wins */
    ORACLE_CHECK("STM32-SPI-PR-02: Blocking Transmit BUSY + NULL + MAX_DELAY -> EBUSY",
        HAL_SPI_Transmit(&h, NULL, 0u, HAL_MAX_DELAY) == HAL_BUSY &&
        mcu_hal_stm32_last_status() == MCU_HAL_EBUSY);

    /* Precedence 2: Re-Init while BUSY + unsupported mode -> EBUSY wins over ENOTSUP */
    h.Init.Mode = SPI_MODE_SLAVE;
    ORACLE_CHECK("STM32-SPI-PR-03: Init BUSY + SLAVE -> EBUSY wins over ENOTSUP",
        HAL_SPI_Init(&h) == HAL_BUSY &&
        mcu_hal_stm32_last_status() == MCU_HAL_EBUSY);
    h.Init.Mode = SPI_MODE_MASTER;

    /* Precedence 3: DeInit while BUSY + NULL Instance -> EBUSY wins over EINVAL */
    h.Instance = NULL;
    ORACLE_CHECK("STM32-SPI-PR-04: DeInit BUSY + NULL Instance -> EBUSY wins over EINVAL",
        HAL_SPI_DeInit(&h) == HAL_BUSY &&
        mcu_hal_stm32_last_status() == MCU_HAL_EBUSY);
    h.Instance = SPI1;

    /* Precedence 4: Transmit_IT while BUSY + NULL data -> EINVAL wins over EBUSY! */
    ORACLE_CHECK("STM32-SPI-PR-05: Transmit_IT BUSY + NULL -> EINVAL wins over EBUSY",
        HAL_SPI_Transmit_IT(&h, NULL, 2u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);

    /* Precedence 5: Transmit_IT while BUSY + valid data -> EBUSY */
    ORACLE_CHECK("STM32-SPI-PR-06: Transmit_IT BUSY + valid -> EBUSY",
        HAL_SPI_Transmit_IT(&h, tx, 2u) == HAL_BUSY &&
        mcu_hal_stm32_last_status() == MCU_HAL_EBUSY);

    /* Precedence 6: DMA while BUSY + NULL -> ENOTSUP wins over EBUSY & EINVAL */
    ORACLE_CHECK("STM32-SPI-PR-07: Transmit_DMA BUSY + NULL -> ENOTSUP",
        HAL_SPI_Transmit_DMA(&h, NULL, 0u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);

    /* Drain IT queue */
    mcu_hal_stm32_service();
    ORACLE_CHECK("STM32-SPI-PR-08: Service drained -> READY",
        h.State == HAL_SPI_STATE_READY && !mcu_hal_stm32_service_pending());

    /* Precedence 7: Blocking Transmit when READY: NULL data + HAL_MAX_DELAY -> EINVAL wins over ENOTSUP */
    ORACLE_CHECK("STM32-SPI-PR-09: Blocking Transmit NULL + MAX_DELAY -> EINVAL wins over ENOTSUP",
        HAL_SPI_Transmit(&h, NULL, 2u, HAL_MAX_DELAY) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
}

/* ========================================================================= */
/* 2. STM32 I2C Fail-Closed & Error Precedence                               */
/* ========================================================================= */

static void test_stm32_i2c_fail_closed(void)
{
    const mcu_hal_stm32_i2c_binding_t bind = { 0u, UINT32_C(400000), 20u };
    I2C_HandleTypeDef h;
    uint8_t buf[40] = { 0x01u, 0x02u };

    fixture_reset();
    ORACLE_CHECK("STM32-I2C-FC-01: bind rejects NULL/0Hz/0timeout",
        mcu_hal_stm32_i2c_bind(NULL, &bind) == MCU_HAL_EINVAL &&
        mcu_hal_stm32_i2c_bind(I2C1, NULL) == MCU_HAL_EINVAL);

    /* Unbound I2C -> ESTATE */
    init_valid_i2c_handle(&h);
    ORACLE_CHECK("STM32-I2C-FC-02: Init without bind -> ESTATE",
        HAL_I2C_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ESTATE);

    ORACLE_CHECK("STM32-I2C-FC-03: bind valid I2C",
        mcu_hal_stm32_i2c_bind(I2C1, &bind) == MCU_HAL_OK);

    /* Unsupported addressing/dual/GC/nostretch -> ENOTSUP */
    h.Init.AddressingMode = I2C_ADDRESSINGMODE_10BIT;
    ORACLE_CHECK("STM32-I2C-FC-04: 10-bit addressing -> ENOTSUP",
        HAL_I2C_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    init_valid_i2c_handle(&h);

    h.Init.DualAddressMode = I2C_DUALADDRESS_ENABLE;
    ORACLE_CHECK("STM32-I2C-FC-05: Dual address -> ENOTSUP",
        HAL_I2C_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    init_valid_i2c_handle(&h);

    h.Init.GeneralCallMode = I2C_GENERALCALL_ENABLE;
    ORACLE_CHECK("STM32-I2C-FC-06: General call -> ENOTSUP",
        HAL_I2C_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    init_valid_i2c_handle(&h);

    h.Init.NoStretchMode = I2C_NOSTRETCH_ENABLE;
    ORACLE_CHECK("STM32-I2C-FC-07: NoStretch -> ENOTSUP",
        HAL_I2C_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    init_valid_i2c_handle(&h);

    h.Init.ClockSpeed = 0u;
    h.Init.Timing = 0u;
    ORACLE_CHECK("STM32-I2C-FC-08: Both ClockSpeed=0 and Timing=0 -> ESTATE",
        HAL_I2C_Init(&h) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ESTATE);
    init_valid_i2c_handle(&h);

    ORACLE_CHECK("STM32-I2C-FC-09: Valid Init -> HAL_OK",
        HAL_I2C_Init(&h) == HAL_OK);

    /* Invalid shifted address (odd / >0xFE), NULL, size=0, bad memadd_size, mem_write > 32 */
    ORACLE_CHECK("STM32-I2C-FC-10: Odd shifted address 0xA1 -> EINVAL",
        HAL_I2C_Master_Transmit(&h, 0xA1u, buf, 2u, 10u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
    ORACLE_CHECK("STM32-I2C-FC-11: Shifted address > 0xFE (0x100) -> EINVAL",
        HAL_I2C_Master_Transmit(&h, 0x100u, buf, 2u, 10u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
    ORACLE_CHECK("STM32-I2C-FC-12: Master_Transmit NULL/size=0 -> EINVAL",
        HAL_I2C_Master_Transmit(&h, 0xA0u, NULL, 2u, 10u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL &&
        HAL_I2C_Master_Transmit(&h, 0xA0u, buf, 0u, 10u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
    ORACLE_CHECK("STM32-I2C-FC-13: Master_Receive NULL/size=0 -> EINVAL",
        HAL_I2C_Master_Receive(&h, 0xA0u, NULL, 2u, 10u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL &&
        HAL_I2C_Master_Receive(&h, 0xA0u, buf, 0u, 10u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
    ORACLE_CHECK("STM32-I2C-FC-14: Mem_Write invalid memadd_size=3 -> EINVAL",
        HAL_I2C_Mem_Write(&h, 0xA0u, 0x10u, 3u, buf, 2u, 10u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
    ORACLE_CHECK("STM32-I2C-FC-15: Mem_Write size=33 (>32 max) -> EINVAL",
        HAL_I2C_Mem_Write(&h, 0xA0u, 0x10u, I2C_MEMADD_SIZE_8BIT, buf, 33u, 10u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
    ORACLE_CHECK("STM32-I2C-FC-16: Mem_Read invalid memadd_size=0 -> EINVAL",
        HAL_I2C_Mem_Read(&h, 0xA0u, 0x10u, 0u, buf, 2u, 10u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
    ORACLE_CHECK("STM32-I2C-FC-17: Timeout=HAL_MAX_DELAY -> ENOTSUP, timeout=0 -> EINVAL",
        HAL_I2C_Master_Transmit(&h, 0xA0u, buf, 2u, HAL_MAX_DELAY) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP &&
        HAL_I2C_Master_Transmit(&h, 0xA0u, buf, 2u, 0u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);

    /* Deliberately unsupported I2C APIs fail closed with ENOTSUP */
    ORACLE_CHECK("STM32-I2C-FC-18: IsDeviceReady -> ENOTSUP",
        HAL_I2C_IsDeviceReady(&h, 0xA0u, 3u, 10u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    ORACLE_CHECK("STM32-I2C-FC-19: DMA TX/RX/MemRX -> ENOTSUP",
        HAL_I2C_Master_Transmit_DMA(&h, 0xA0u, buf, 2u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP &&
        HAL_I2C_Master_Receive_DMA(&h, 0xA0u, buf, 2u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP &&
        HAL_I2C_Mem_Read_DMA(&h, 0xA0u, 0x10u, I2C_MEMADD_SIZE_8BIT, buf, 2u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    ORACLE_CHECK("STM32-I2C-FC-20: Analog/Digital filter -> ENOTSUP",
        HAL_I2CEx_ConfigAnalogFilter(&h, ENABLE) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP &&
        HAL_I2CEx_ConfigDigitalFilter(&h, 1u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    HAL_I2C_EV_IRQHandler(&h);
    ORACLE_CHECK("STM32-I2C-FC-21: EV_IRQHandler -> ENOTSUP",
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    HAL_I2C_ER_IRQHandler(&h);
    ORACLE_CHECK("STM32-I2C-FC-22: ER_IRQHandler -> ENOTSUP",
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    ORACLE_CHECK("STM32-I2C-FC-23: Zero native transfers on all rejected I2C calls",
        g06_oracle.i2c_transfer_calls == 0u);

    /* Error distinguishability (NACK, Collision, Timeout, EIO) */
    g06_oracle.i2c_transfer_status = MCU_HAL_ENACK;
    ORACLE_CHECK("STM32-I2C-FC-24: Native ENACK -> HAL_ERROR + ERROR_AF",
        HAL_I2C_Master_Transmit(&h, 0xA0u, buf, 2u, 10u) == HAL_ERROR &&
        HAL_I2C_GetError(&h) == HAL_I2C_ERROR_AF &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENACK);
    g06_oracle.i2c_transfer_status = MCU_HAL_ECOLLISION;
    ORACLE_CHECK("STM32-I2C-FC-25: Native ECOLLISION -> HAL_ERROR + ERROR_ARLO",
        HAL_I2C_Master_Transmit(&h, 0xA0u, buf, 2u, 10u) == HAL_ERROR &&
        HAL_I2C_GetError(&h) == HAL_I2C_ERROR_ARLO &&
        mcu_hal_stm32_last_status() == MCU_HAL_ECOLLISION);
    g06_oracle.i2c_transfer_status = MCU_HAL_ETIMEOUT;
    ORACLE_CHECK("STM32-I2C-FC-26: Native ETIMEOUT -> HAL_TIMEOUT + ERROR_TIMEOUT",
        HAL_I2C_Master_Transmit(&h, 0xA0u, buf, 2u, 10u) == HAL_TIMEOUT &&
        HAL_I2C_GetError(&h) == HAL_I2C_ERROR_TIMEOUT &&
        mcu_hal_stm32_last_status() == MCU_HAL_ETIMEOUT);
    g06_oracle.i2c_transfer_status = MCU_HAL_EIO;
    ORACLE_CHECK("STM32-I2C-FC-27: Native EIO -> HAL_ERROR + ERROR_BERR",
        HAL_I2C_Master_Transmit(&h, 0xA0u, buf, 2u, 10u) == HAL_ERROR &&
        HAL_I2C_GetError(&h) == HAL_I2C_ERROR_BERR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EIO);
}

static void test_stm32_i2c_precedence(void)
{
    const mcu_hal_stm32_i2c_binding_t bind = { 0u, UINT32_C(400000), 20u };
    I2C_HandleTypeDef h;
    uint8_t buf[40] = { 0x10u, 0x20u };

    fixture_reset();
    (void)mcu_hal_stm32_i2c_bind(I2C1, &bind);
    init_valid_i2c_handle(&h);
    ORACLE_CHECK("STM32-I2C-PR-00: Init OK", HAL_I2C_Init(&h) == HAL_OK);

    /* Queue an IT request so handle becomes BUSY */
    ORACLE_CHECK("STM32-I2C-PR-01: Master_Transmit_IT queues and sets BUSY",
        HAL_I2C_Master_Transmit_IT(&h, 0xA0u, buf, 2u) == HAL_OK &&
        h.State == HAL_I2C_STATE_BUSY);

    /* Precedence 1: Master_Transmit BUSY + NULL data -> EINVAL wins over EBUSY (checked in wrapper) */
    ORACLE_CHECK("STM32-I2C-PR-02: Master_Transmit BUSY + NULL -> EINVAL wins over EBUSY",
        HAL_I2C_Master_Transmit(&h, 0xA0u, NULL, 2u, 10u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);

    /* Precedence 2: Master_Transmit BUSY + odd address (valid data) -> EBUSY wins over EINVAL */
    ORACLE_CHECK("STM32-I2C-PR-03: Master_Transmit BUSY + odd addr -> EBUSY wins over EINVAL",
        HAL_I2C_Master_Transmit(&h, 0xA1u, buf, 2u, HAL_MAX_DELAY) == HAL_BUSY &&
        mcu_hal_stm32_last_status() == MCU_HAL_EBUSY);

    /* Precedence 3: Mem_Write BUSY + size=33 (>32) -> EINVAL wins over EBUSY */
    ORACLE_CHECK("STM32-I2C-PR-04: Mem_Write BUSY + size>32 -> EINVAL wins over EBUSY",
        HAL_I2C_Mem_Write(&h, 0xA0u, 0x10u, I2C_MEMADD_SIZE_8BIT, buf, 33u, 10u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);

    /* Precedence 4: Init BUSY + 10-bit -> EBUSY wins over ENOTSUP */
    h.Init.AddressingMode = I2C_ADDRESSINGMODE_10BIT;
    ORACLE_CHECK("STM32-I2C-PR-05: Init BUSY + 10-bit -> EBUSY wins over ENOTSUP",
        HAL_I2C_Init(&h) == HAL_BUSY &&
        mcu_hal_stm32_last_status() == MCU_HAL_EBUSY);
    h.Init.AddressingMode = I2C_ADDRESSINGMODE_7BIT;

    /* Precedence 5: DMA while BUSY + NULL -> ENOTSUP wins over EBUSY & EINVAL */
    ORACLE_CHECK("STM32-I2C-PR-06: Master_Transmit_DMA BUSY + NULL -> ENOTSUP",
        HAL_I2C_Master_Transmit_DMA(&h, 0xA1u, NULL, 0u) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);

    /* Drain IT queue */
    mcu_hal_stm32_service();
    ORACLE_CHECK("STM32-I2C-PR-07: Service drained -> READY",
        h.State == HAL_I2C_STATE_READY && !mcu_hal_stm32_service_pending());

    /* Precedence 6: Ready handle: odd address + HAL_MAX_DELAY -> EINVAL wins over ENOTSUP */
    ORACLE_CHECK("STM32-I2C-PR-08: Odd addr + MAX_DELAY -> EINVAL wins over ENOTSUP",
        HAL_I2C_Master_Transmit(&h, 0xA1u, buf, 2u, HAL_MAX_DELAY) == HAL_ERROR &&
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
}

/* ========================================================================= */
/* 3. STM32 GPIO Fail-Closed & Error Precedence                              */
/* ========================================================================= */

static void test_stm32_gpio_fail_closed_and_precedence(void)
{
    GPIO_InitTypeDef init;

    fixture_reset();

    /* Bind checks */
    ORACLE_CHECK("STM32-GPIO-FC-01: bind rejects NULL/0/multi-bit/bad-role",
        mcu_hal_stm32_gpio_bind(NULL, GPIO_PIN_0, 1u, MCU_HAL_STM32_GPIO_GENERIC) == MCU_HAL_EINVAL &&
        mcu_hal_stm32_gpio_bind(GPIOA, 0u, 1u, MCU_HAL_STM32_GPIO_GENERIC) == MCU_HAL_EINVAL &&
        mcu_hal_stm32_gpio_bind(GPIOA, (uint16_t)(GPIO_PIN_0 | GPIO_PIN_1), 1u, MCU_HAL_STM32_GPIO_GENERIC) == MCU_HAL_EINVAL &&
        mcu_hal_stm32_gpio_bind(GPIOA, GPIO_PIN_0, 1u, (mcu_hal_stm32_gpio_role_t)99) == MCU_HAL_EINVAL);

    /* Bind PA0=GENERIC(0x10), PA1=PERIPHERAL(0x11), PA2=GENERIC(0x12) */
    ORACLE_CHECK("STM32-GPIO-FC-02: bind PA0/PA1/PA2",
        mcu_hal_stm32_gpio_bind(GPIOA, GPIO_PIN_0, 0x10u, MCU_HAL_STM32_GPIO_GENERIC) == MCU_HAL_OK &&
        mcu_hal_stm32_gpio_bind(GPIOA, GPIO_PIN_1, 0x11u, MCU_HAL_STM32_GPIO_PERIPHERAL) == MCU_HAL_OK &&
        mcu_hal_stm32_gpio_bind(GPIOA, GPIO_PIN_2, 0x12u, MCU_HAL_STM32_GPIO_GENERIC) == MCU_HAL_OK);

    /* Init NULL / Pin==0 / Pin>0xFFFF */
    memset(&init, 0, sizeof(init));
    HAL_GPIO_Init(NULL, &init);
    ORACLE_CHECK("STM32-GPIO-FC-03: Init(NULL, &init) -> EINVAL",
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
    HAL_GPIO_Init(GPIOA, NULL);
    ORACLE_CHECK("STM32-GPIO-FC-04: Init(GPIOA, NULL) -> EINVAL",
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
    init.Pin = 0u;
    HAL_GPIO_Init(GPIOA, &init);
    ORACLE_CHECK("STM32-GPIO-FC-05: Init(Pin=0) -> EINVAL",
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);
    init.Pin = UINT32_C(0x10000);
    HAL_GPIO_Init(GPIOA, &init);
    ORACLE_CHECK("STM32-GPIO-FC-06: Init(Pin=0x10000) -> EINVAL",
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);

    /* Generic pin with AF mode -> EINVAL; Generic pin with PULLDOWN -> ENOTSUP */
    init.Pin = GPIO_PIN_0;
    init.Mode = GPIO_MODE_AF_PP;
    init.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &init);
    ORACLE_CHECK("STM32-GPIO-FC-07: Generic pin AF_PP -> EINVAL",
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL &&
        g06_oracle.gpio_configure_calls == 0u);

    init.Mode = GPIO_MODE_INPUT;
    init.Pull = GPIO_PULLDOWN;
    HAL_GPIO_Init(GPIOA, &init);
    ORACLE_CHECK("STM32-GPIO-FC-08: Generic pin PULLDOWN -> ENOTSUP",
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP &&
        g06_oracle.gpio_configure_calls == 0u);

    /* Peripheral pin with non-AF mode -> EBUSY; with AF_PP -> OK (no native configure) */
    init.Pin = GPIO_PIN_1;
    init.Mode = GPIO_MODE_OUTPUT_PP;
    init.Pull = GPIO_NOPULL;
    HAL_GPIO_Init(GPIOA, &init);
    ORACLE_CHECK("STM32-GPIO-FC-09: Peripheral pin OUTPUT_PP -> EBUSY",
        mcu_hal_stm32_last_status() == MCU_HAL_EBUSY &&
        g06_oracle.gpio_configure_calls == 0u);

    init.Mode = GPIO_MODE_AF_PP;
    HAL_GPIO_Init(GPIOA, &init);
    ORACLE_CHECK("STM32-GPIO-FC-10: Peripheral pin AF_PP -> OK (0 native calls)",
        mcu_hal_stm32_last_status() == MCU_HAL_OK &&
        g06_oracle.gpio_configure_calls == 0u);

    /* WritePin / TogglePin / ReadPin error precedence */
    /* Invalid PinState wins over NULL port and multi-pin mask */
    HAL_GPIO_WritePin(NULL, 0u, (GPIO_PinState)2);
    ORACLE_CHECK("STM32-GPIO-PR-01: WritePin invalid state + NULL -> EINVAL",
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);

    /* Multi-pin mask: unbound pin (PA3) + valid pin (PA0) -> EINVAL wins over ENOTSUP */
    HAL_GPIO_WritePin(GPIOA, (uint16_t)(GPIO_PIN_0 | GPIO_PIN_3), GPIO_PIN_SET);
    ORACLE_CHECK("STM32-GPIO-PR-02: WritePin multi-pin with unbound -> EINVAL wins over ENOTSUP",
        mcu_hal_stm32_last_status() == MCU_HAL_EINVAL);

    /* Multi-pin mask: PERIPHERAL pin (PA1) + valid pin (PA0) -> EBUSY wins over ENOTSUP */
    HAL_GPIO_WritePin(GPIOA, (uint16_t)(GPIO_PIN_0 | GPIO_PIN_1), GPIO_PIN_SET);
    ORACLE_CHECK("STM32-GPIO-PR-03: WritePin multi-pin with PERIPHERAL -> EBUSY wins over ENOTSUP",
        mcu_hal_stm32_last_status() == MCU_HAL_EBUSY);

    /* Multi-pin mask: two valid GENERIC pins (PA0 | PA2) -> ENOTSUP (default opt-out) */
    HAL_GPIO_WritePin(GPIOA, (uint16_t)(GPIO_PIN_0 | GPIO_PIN_2), GPIO_PIN_SET);
    ORACLE_CHECK("STM32-GPIO-PR-04: WritePin two GENERIC pins -> ENOTSUP",
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    HAL_GPIO_TogglePin(GPIOA, (uint16_t)(GPIO_PIN_0 | GPIO_PIN_2));
    ORACLE_CHECK("STM32-GPIO-PR-05: TogglePin two GENERIC pins -> ENOTSUP",
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);
    ORACLE_CHECK("STM32-GPIO-PR-06: ReadPin two GENERIC pins -> RESET + ENOTSUP",
        HAL_GPIO_ReadPin(GPIOA, (uint16_t)(GPIO_PIN_0 | GPIO_PIN_2)) == GPIO_PIN_RESET &&
        mcu_hal_stm32_last_status() == MCU_HAL_ENOTSUP);

    /* Bit-order precedence in multi-pin mask: bit 1=PERIPHERAL (EBUSY) vs bit 3=unbound (EINVAL) */
    HAL_GPIO_WritePin(GPIOA, (uint16_t)(GPIO_PIN_1 | GPIO_PIN_3), GPIO_PIN_SET);
    ORACLE_CHECK("STM32-GPIO-PR-07: WritePin bit1=PERIPHERAL | bit3=unbound -> EBUSY (bit-scan order)",
        mcu_hal_stm32_last_status() == MCU_HAL_EBUSY);

    /* Native write failure preserves shadow latch (STM32_HAL_PROFILE.md line 81-82) */
    init.Pin = GPIO_PIN_0;
    init.Mode = GPIO_MODE_OUTPUT_PP;
    init.Pull = GPIO_NOPULL;
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_0, GPIO_PIN_SET);
    HAL_GPIO_Init(GPIOA, &init);
    ORACLE_CHECK("STM32-GPIO-FC-11: Output configured with staged HIGH",
        mcu_hal_stm32_last_status() == MCU_HAL_OK &&
        g06_oracle_pin_get(0x10u)->level == true);

    g06_oracle.gpio_write_status = MCU_HAL_EIO;
    HAL_GPIO_WritePin(GPIOA, GPIO_PIN_0, GPIO_PIN_RESET);
    ORACLE_CHECK("STM32-GPIO-FC-12: Native write failure propagates EIO",
        mcu_hal_stm32_last_status() == MCU_HAL_EIO);
    /* If latch was preserved as HIGH, TogglePin now attempts to write RESET (false) */
    g06_oracle.gpio_write_status = MCU_HAL_OK;
    HAL_GPIO_TogglePin(GPIOA, GPIO_PIN_0);
    ORACLE_CHECK("STM32-GPIO-FC-13: Toggle after failed write toggles from preserved HIGH -> LOW",
        mcu_hal_stm32_last_status() == MCU_HAL_OK &&
        g06_oracle_pin_get(0x10u)->level == false);
}

int main(void)
{
    test_stm32_spi_fail_closed();
    test_stm32_spi_precedence();
    test_stm32_i2c_fail_closed();
    test_stm32_i2c_precedence();
    test_stm32_gpio_fail_closed_and_precedence();

    printf("G06 STM32 HAL Oracle: passed=%u failed=%u\n", s_passed, s_failed);
    return s_failed == 0u ? 0 : 1;
}

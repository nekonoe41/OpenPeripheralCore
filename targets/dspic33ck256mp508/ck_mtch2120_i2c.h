#ifndef CK_MTCH2120_I2C_H
#define CK_MTCH2120_I2C_H
#include "mcu_hal/time.h"
#include "touch/mtch2120.h"

/* Exact dsPIC33CK256MP508 I2C1, default SCL1/RB8 + SDA1/RB9.
 * Exclusive separate image: do not open native I2C1 or use these pins for
 * native touch. ALTI2C1=OFF, FRC 8 MHz / FCY 4 MHz, external 3.3 V pullups.
 */
typedef struct {
    const uint8_t *tx;
    uint8_t *rx;
    size_t tx_length, rx_length, tx_index, rx_index;
    mcu_hal_deadline_t deadline;
    mcu_hal_tick_t timeout_ticks;
    mcu_hal_tick_t initialized_at;
    mtch2120_bus_status_t completion;
    uint8_t address, state;
    bool initialized, busy, settled;
} ck_mtch2120_i2c_t;

mcu_hal_status_t ck_mtch2120_i2c_initialize(ck_mtch2120_i2c_t *bus,
    mcu_hal_tick_t timeout_ticks, mtch2120_transport_t *transport);

#endif

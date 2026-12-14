/**
 * @file    drv_vsensor_i2c.h
 * @brief   Driver for an I2C environment sensor with a register map.
 *
 * The protocol is my own definition and behaves like a typical I2C sensor.
 * It is exercised by the host simulation (tools/sim); on the board no device
 * is attached yet, so the driver's error paths (NACK, bus recovery) are what
 * I test there. Register map:
 *
 *   Reg  | Name      | Description
 *   -----+-----------+--------------------------------------------------
 *   0x00 | TEMP_H    | temperature, int16 big-endian, centi-degrees C
 *   0x01 | TEMP_L    |
 *   0x02 | HUM_H     | relative humidity, uint16 big-endian, centi-percent
 *   0x03 | HUM_L     |
 *   0x04 | COUNTER   | increments every new measurement (0..255)
 *   0x0F | WHO_AM_I  | always 0xA5
 *
 * Bus recovery: if the MCU resets in the middle of a read, the slave can be
 * left holding SDA low, waiting for clocks that never come. The STM32 I2C
 * peripheral then reports BUSY forever. vsensor_i2c_bus_recover() turns the
 * pins into GPIOs, clocks SCL up to 9 times until the slave lets go of SDA,
 * sends a STOP and re-initialises the peripheral (I2C-bus spec UM10204, 3.1.16).
 */
#ifndef APP_DRV_VSENSOR_I2C_H
#define APP_DRV_VSENSOR_I2C_H

#include "stm32f4xx_hal.h"
#include "app/vsensor_codec.h"
#include <stdint.h>

#define VSENSOR_I2C_ADDR_7BIT 0x48u
#define VSENSOR_REG_DATA      0x00u
#define VSENSOR_REG_WHO_AM_I  0x0Fu
#define VSENSOR_WHO_AM_I_VAL  0xA5u

typedef struct {
    uint32_t reads;
    uint32_t hal_errors;    /* NACK, bus error, arbitration lost          */
    uint32_t timeouts;
    uint32_t busy;          /* BUSY flag stuck -> triggers bus recovery   */
    uint32_t range_errors;  /* data arrived but is physically impossible  */
    uint32_t recoveries;
    uint32_t last_hal_error_code; /* hi2c->ErrorCode of the last failure  */
} vsensor_i2c_stats_t;

/** Checks WHO_AM_I. Pins are needed for bus recovery (SCL/SDA, same port). */
HAL_StatusTypeDef vsensor_i2c_init(I2C_HandleTypeDef *hi2c, GPIO_TypeDef *port,
                                   uint16_t scl_pin, uint16_t sda_pin);
HAL_StatusTypeDef vsensor_i2c_read(vsensor_i2c_data_t *out);
HAL_StatusTypeDef vsensor_i2c_bus_recover(void);
const vsensor_i2c_stats_t *vsensor_i2c_stats(void);

/** Scan the bus and print every address that ACKs (diagnostic command). */
void i2c_bus_scan(I2C_HandleTypeDef *hi2c);

#endif /* APP_DRV_VSENSOR_I2C_H */

/**
 * @file    drv_vsensor_spi.h
 * @brief   Driver for the "virtual accelerometer" on SPI (emulated by ESP32-S3).
 *
 * Protocol: the STM32 (master) pulls CS low and clocks 9 bytes.
 *   MOSI: 0x01 (READ_FRAME command) followed by 8 x 0x00
 *   MISO: a 9-byte frame prepared in advance by the ESP32 (see vsensor_codec.h)
 */
#ifndef APP_DRV_VSENSOR_SPI_H
#define APP_DRV_VSENSOR_SPI_H

#include "stm32f4xx_hal.h"
#include "app/vsensor_codec.h"
#include <stdint.h>

#define VSENSOR_SPI_CMD_READ    0x01u
/* Time between CS falling and the first SCK edge. The ESP32 SPI slave is a
 * software-assisted peripheral and needs a moment to arm after CS. */
#define VSENSOR_SPI_CS_SETUP_US 10u

typedef struct {
    uint32_t frames;
    uint32_t hal_errors;
    uint32_t header_errors;
    uint32_t checksum_errors;
    uint32_t range_errors;
    uint32_t missed_frames;  /* sequence-number gaps */
    uint8_t  last_raw[VSC_SPI_FRAME_LEN]; /* last frame on the wire, for `spi` */
} vsensor_spi_stats_t;

void              vsensor_spi_init(SPI_HandleTypeDef *hspi, GPIO_TypeDef *cs_port, uint16_t cs_pin);
HAL_StatusTypeDef vsensor_spi_read(vsensor_spi_data_t *out);

/** Re-initialise SPI in mode 0..3 (CPOL/CPHA) - for the "wrong mode" lab. */
HAL_StatusTypeDef vsensor_spi_set_mode(uint8_t mode);
uint8_t           vsensor_spi_get_mode(void);
const vsensor_spi_stats_t *vsensor_spi_stats(void);

#endif /* APP_DRV_VSENSOR_SPI_H */

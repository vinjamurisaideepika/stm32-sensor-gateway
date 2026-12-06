/**
 * @file    drv_vsensor_spi.c
 * @brief   SPI driver for the ESP32-emulated accelerometer.
 *
 * Chip select is driven manually as a GPIO ("software NSS"). That keeps
 * the CS-to-first-clock delay under my control (the ESP32 slave needs time
 * to arm) and lets more devices share the bus later.
 */
#include "app/drv_vsensor_spi.h"
#include "app/diag.h"
#include <string.h>

#define SPI_TIMEOUT_MS 10U

static SPI_HandleTypeDef  *s_hspi;
static GPIO_TypeDef       *s_cs_port;
static uint16_t            s_cs_pin;
static vsensor_spi_stats_t s_stats;
static bool                s_have_seq;
static uint8_t             s_last_seq;

static inline void cs_low(void)  { HAL_GPIO_WritePin(s_cs_port, s_cs_pin, GPIO_PIN_RESET); }
static inline void cs_high(void) { HAL_GPIO_WritePin(s_cs_port, s_cs_pin, GPIO_PIN_SET); }

void vsensor_spi_init(SPI_HandleTypeDef *hspi, GPIO_TypeDef *cs_port, uint16_t cs_pin)
{
    s_hspi    = hspi;
    s_cs_port = cs_port;
    s_cs_pin  = cs_pin;
    cs_high(); /* idle: device not selected */
}

HAL_StatusTypeDef vsensor_spi_read(vsensor_spi_data_t *out)
{
    uint8_t tx[VSC_SPI_FRAME_LEN] = { VSENSOR_SPI_CMD_READ };
    uint8_t rx[VSC_SPI_FRAME_LEN] = { 0 };

    cs_low();
    diag_delay_us(VSENSOR_SPI_CS_SETUP_US);
    HAL_StatusTypeDef st = HAL_SPI_TransmitReceive(s_hspi, tx, rx, sizeof tx, SPI_TIMEOUT_MS);
    cs_high();
    memcpy(s_stats.last_raw, rx, sizeof rx);
    if (st != HAL_OK) {
        s_stats.hal_errors++;
        return st;
    }

    /* Validate the frame before trusting any of it. */
    vsc_status_t v = vsc_decode_spi(rx, sizeof rx, out);
    switch (v) {
    case VSC_OK:
        break;
    case VSC_ERR_HEADER:   s_stats.header_errors++;   return HAL_ERROR;
    case VSC_ERR_CHECKSUM: s_stats.checksum_errors++; return HAL_ERROR;
    default:               s_stats.range_errors++;    return HAL_ERROR;
    }

    s_stats.frames++;
    if (s_have_seq) {
        s_stats.missed_frames += vsc_seq_missed(s_last_seq, out->seq);
    }
    s_last_seq = out->seq;
    s_have_seq = true;
    return HAL_OK;
}

HAL_StatusTypeDef vsensor_spi_set_mode(uint8_t mode)
{
    if (mode > 3u) {
        return HAL_ERROR;
    }
    s_hspi->Init.CLKPolarity = (mode & 2u) ? SPI_POLARITY_HIGH : SPI_POLARITY_LOW;
    s_hspi->Init.CLKPhase    = (mode & 1u) ? SPI_PHASE_2EDGE : SPI_PHASE_1EDGE;
    __HAL_SPI_DISABLE(s_hspi);
    s_have_seq = false;
    return HAL_SPI_Init(s_hspi);
}

uint8_t vsensor_spi_get_mode(void)
{
    uint8_t mode = 0;
    if (s_hspi->Init.CLKPolarity == SPI_POLARITY_HIGH) mode |= 2u;
    if (s_hspi->Init.CLKPhase == SPI_PHASE_2EDGE)      mode |= 1u;
    return mode;
}

const vsensor_spi_stats_t *vsensor_spi_stats(void)
{
    return &s_stats;
}

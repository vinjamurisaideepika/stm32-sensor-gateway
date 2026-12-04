/**
 * @file    vsensor_codec.c
 * @brief   Byte-level decoding of the I2C / SPI sensor data (no HAL).
 */
#include "app/vsensor_codec.h"

static int16_t be16s(const uint8_t *p) { return (int16_t)(uint16_t)(((uint16_t)p[0] << 8) | p[1]); }
static uint16_t be16u(const uint8_t *p) { return (uint16_t)(((uint16_t)p[0] << 8) | p[1]); }

static int in_range(int16_t v, int16_t lim) { return v >= -lim && v <= lim; }

uint8_t vsc_xor(const uint8_t *buf, size_t len)
{
    uint8_t x = 0;
    for (size_t i = 0; i < len; i++) {
        x ^= buf[i];
    }
    return x;
}

vsc_status_t vsc_decode_i2c(const uint8_t *buf, size_t len, vsensor_i2c_data_t *out)
{
    if (buf == NULL || out == NULL || len < VSC_I2C_BLOCK_LEN) {
        return VSC_ERR_ARG;
    }
    vsensor_i2c_data_t d;
    d.temp_cdeg     = be16s(&buf[0]);
    d.humidity_cpct = be16u(&buf[2]);
    d.counter       = buf[4];

    /* A floating SDA line reads as 0xFF..: -0.01 C and 655.35 % RH.
     * The humidity check catches it. */
    if (d.temp_cdeg < VSC_TEMP_MIN_CDEG || d.temp_cdeg > VSC_TEMP_MAX_CDEG ||
        d.humidity_cpct > VSC_HUM_MAX_CPCT) {
        return VSC_ERR_RANGE;
    }
    *out = d;
    return VSC_OK;
}

vsc_status_t vsc_decode_spi(const uint8_t *frame, size_t len, vsensor_spi_data_t *out)
{
    if (frame == NULL || out == NULL || len < VSC_SPI_FRAME_LEN) {
        return VSC_ERR_ARG;
    }
    /* Check the header first: with a wrong CPOL/CPHA the master samples on
     * the wrong edge and the whole stream arrives shifted by one bit, so
     * 0xA5 turns into something like 0x4A/0x4B or 0x52/0xD2. */
    if (frame[0] != VSC_SPI_HEADER) {
        return VSC_ERR_HEADER;
    }
    if (vsc_xor(frame, VSC_SPI_FRAME_LEN - 1u) != frame[VSC_SPI_FRAME_LEN - 1u]) {
        return VSC_ERR_CHECKSUM;
    }
    vsensor_spi_data_t d;
    d.seq   = frame[1];
    d.ax_mg = be16s(&frame[2]);
    d.ay_mg = be16s(&frame[4]);
    d.az_mg = be16s(&frame[6]);
    if (!in_range(d.ax_mg, VSC_ACCEL_MAX_MG) || !in_range(d.ay_mg, VSC_ACCEL_MAX_MG) ||
        !in_range(d.az_mg, VSC_ACCEL_MAX_MG)) {
        return VSC_ERR_RANGE;
    }
    *out = d;
    return VSC_OK;
}

uint8_t vsc_seq_missed(uint8_t prev, uint8_t now)
{
    return (uint8_t)(now - prev - 1u); /* uint8 arithmetic wraps for free */
}

const char *vsc_status_str(vsc_status_t st)
{
    switch (st) {
    case VSC_OK:           return "ok";
    case VSC_ERR_HEADER:   return "bad-header";
    case VSC_ERR_CHECKSUM: return "bad-checksum";
    case VSC_ERR_RANGE:    return "out-of-range";
    case VSC_ERR_ARG:      return "bad-arg";
    default:               return "?";
    }
}

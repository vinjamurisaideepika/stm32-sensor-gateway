/**
 * @file    vsensor_codec.h
 * @brief   Decoding and validation of the raw bytes coming from the two
 *          ESP32-emulated sensors. Kept free of HAL so it is unit-tested on
 *          the host: every byte-order or checksum bug shows up in `make test`
 *          before it ever reaches the board.
 *
 * I2C register block (read from reg 0x00, 5 bytes, big-endian):
 *   [0..1] temperature int16 centi-C   [2..3] humidity uint16 centi-%
 *   [4]    measurement counter
 *
 * SPI frame (9 bytes):
 *   [0] 0xA5 header  [1] sequence  [2..7] X,Y,Z int16 BE milli-g
 *   [8] XOR of bytes 0..7
 */
#ifndef APP_VSENSOR_CODEC_H
#define APP_VSENSOR_CODEC_H

#include <stddef.h>
#include <stdint.h>

#define VSC_I2C_BLOCK_LEN  5u
#define VSC_SPI_FRAME_LEN  9u
#define VSC_SPI_HEADER     0xA5u

/* Physically plausible limits used to reject corrupted reads. */
#define VSC_TEMP_MIN_CDEG  (-4000)
#define VSC_TEMP_MAX_CDEG  12500
#define VSC_HUM_MAX_CPCT   10000u
#define VSC_ACCEL_MAX_MG   16000

typedef enum {
    VSC_OK = 0,
    VSC_ERR_HEADER,   /* SPI: first byte is not 0xA5 (wrong SPI mode, CS timing) */
    VSC_ERR_CHECKSUM, /* SPI: bytes corrupted on the wire                        */
    VSC_ERR_RANGE,    /* value outside physical limits                           */
    VSC_ERR_ARG
} vsc_status_t;

typedef struct {
    int16_t  temp_cdeg;
    uint16_t humidity_cpct;
    uint8_t  counter;
} vsensor_i2c_data_t;

typedef struct {
    uint8_t seq;
    int16_t ax_mg, ay_mg, az_mg;
} vsensor_spi_data_t;

uint8_t      vsc_xor(const uint8_t *buf, size_t len);
vsc_status_t vsc_decode_i2c(const uint8_t *buf, size_t len, vsensor_i2c_data_t *out);
vsc_status_t vsc_decode_spi(const uint8_t *frame, size_t len, vsensor_spi_data_t *out);

/** Frames lost between two sequence numbers (handles 255 -> 0 wrap). */
uint8_t vsc_seq_missed(uint8_t prev, uint8_t now);

const char *vsc_status_str(vsc_status_t st);

#endif /* APP_VSENSOR_CODEC_H */

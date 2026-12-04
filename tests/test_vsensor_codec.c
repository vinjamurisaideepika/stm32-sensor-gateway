#include "test_framework.h"
#include "app/vsensor_codec.h"

/* Build a valid SPI frame the same way the ESP32 emulator does. */
static void make_frame(uint8_t f[9], uint8_t seq, int16_t x, int16_t y, int16_t z)
{
    f[0] = 0xA5; f[1] = seq;
    f[2] = (uint8_t)((uint16_t)x >> 8); f[3] = (uint8_t)x;
    f[4] = (uint8_t)((uint16_t)y >> 8); f[5] = (uint8_t)y;
    f[6] = (uint8_t)((uint16_t)z >> 8); f[7] = (uint8_t)z;
    f[8] = vsc_xor(f, 8);
}

static void test_spi_valid_frame(void)
{
    uint8_t f[9];
    vsensor_spi_data_t d;
    make_frame(f, 42, 12, -980, 150);
    EXPECT_EQ_INT(VSC_OK, vsc_decode_spi(f, sizeof f, &d));
    EXPECT_EQ_INT(42, d.seq);
    EXPECT_EQ_INT(12, d.ax_mg);
    EXPECT_EQ_INT(-980, d.ay_mg); /* sign extension of big-endian int16 */
    EXPECT_EQ_INT(150, d.az_mg);
}

/* SPI mode mismatch shifts the stream by one bit: 0xA5 -> 0x52.
 * Must be reported as a header error, not as garbage data. */
static void test_spi_shifted_header(void)
{
    uint8_t f[9];
    vsensor_spi_data_t d;
    make_frame(f, 1, 0, 0, 1000);
    f[0] = 0xA5 >> 1;
    EXPECT_EQ_INT(VSC_ERR_HEADER, vsc_decode_spi(f, sizeof f, &d));
}

static void test_spi_all_ff_is_rejected(void)
{
    /* MISO floating high / slave not driving: every byte reads 0xFF. */
    uint8_t f[9] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    vsensor_spi_data_t d;
    EXPECT_EQ_INT(VSC_ERR_HEADER, vsc_decode_spi(f, sizeof f, &d));
}

static void test_spi_single_bit_flip_detected(void)
{
    uint8_t f[9];
    vsensor_spi_data_t d;
    for (int byte = 1; byte < 8; byte++) {
        for (int bit = 0; bit < 8; bit++) {
            make_frame(f, 7, 100, 200, 300);
            f[byte] ^= (uint8_t)(1u << bit);
            EXPECT_EQ_INT(VSC_ERR_CHECKSUM, vsc_decode_spi(f, sizeof f, &d));
        }
    }
}

static void test_spi_range_check(void)
{
    uint8_t f[9];
    vsensor_spi_data_t d;
    make_frame(f, 1, 0, 0, 20000); /* 20 g from a +-16 g part: impossible */
    EXPECT_EQ_INT(VSC_ERR_RANGE, vsc_decode_spi(f, sizeof f, &d));
}

static void test_spi_short_buffer(void)
{
    uint8_t f[9];
    vsensor_spi_data_t d;
    make_frame(f, 1, 0, 0, 0);
    EXPECT_EQ_INT(VSC_ERR_ARG, vsc_decode_spi(f, 8, &d));
}

static void test_i2c_decode(void)
{
    const uint8_t buf[5] = { 0x09, 0x06, 0x11, 0x94, 0x2A }; /* 23.10 C, 45.00 % */
    vsensor_i2c_data_t d;
    EXPECT_EQ_INT(VSC_OK, vsc_decode_i2c(buf, sizeof buf, &d));
    EXPECT_EQ_INT(2310, d.temp_cdeg);
    EXPECT_EQ_INT(4500, d.humidity_cpct);
    EXPECT_EQ_INT(42, d.counter);
}

static void test_i2c_negative_temperature(void)
{
    const uint8_t buf[5] = { 0xFE, 0x0C, 0x00, 0x00, 0x00 }; /* -5.00 C */
    vsensor_i2c_data_t d;
    EXPECT_EQ_INT(VSC_OK, vsc_decode_i2c(buf, sizeof buf, &d));
    EXPECT_EQ_INT(-500, d.temp_cdeg);
}

static void test_i2c_floating_bus_rejected(void)
{
    const uint8_t buf[5] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };
    vsensor_i2c_data_t d = { 1, 2, 3 };
    EXPECT_EQ_INT(VSC_ERR_RANGE, vsc_decode_i2c(buf, sizeof buf, &d));
    EXPECT_EQ_INT(1, d.temp_cdeg); /* output untouched on error */
}

static void test_seq_missed(void)
{
    EXPECT_EQ_INT(0, vsc_seq_missed(10, 11));
    EXPECT_EQ_INT(2, vsc_seq_missed(10, 13));
    EXPECT_EQ_INT(0, vsc_seq_missed(255, 0)); /* wrap-around is not a loss */
    EXPECT_EQ_INT(1, vsc_seq_missed(254, 0));
}

void suite_vsensor_codec(void)
{
    printf("vsensor_codec\n");
    RUN_TEST(test_spi_valid_frame);
    RUN_TEST(test_spi_shifted_header);
    RUN_TEST(test_spi_all_ff_is_rejected);
    RUN_TEST(test_spi_single_bit_flip_detected);
    RUN_TEST(test_spi_range_check);
    RUN_TEST(test_spi_short_buffer);
    RUN_TEST(test_i2c_decode);
    RUN_TEST(test_i2c_negative_temperature);
    RUN_TEST(test_i2c_floating_bus_rejected);
    RUN_TEST(test_seq_missed);
}

/*
 * Host simulation of the gateway data path.
 *
 * Generates sensor signals (temperature, humidity, acceleration), packs them into
 * the real I2C register block / SPI frame bytes, and pushes them through
 * the firmware's own vsensor_codec, sensor_health and telemetry modules.
 * Output: one JSON line per sample (like `format json` on the board) plus
 * [info]/[warn] lines, so it can be fed into tools/host/gateway_bridge.py.
 *
 * Injected faults (sample index at 10 Hz):
 *   300..349  SPI clock mode mismatch: MISO stream shifted by one bit
 *   600..659  I2C sensor unplugged (every read fails)
 *   800       one SPI frame missed by the slave (sequence gap)
 *
 *   gateway_sim > sim.log        (deterministic, no randomness)
 */
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "app/sensor_health.h"
#include "app/telemetry.h"
#include "app/vsensor_codec.h"

#define N_SAMPLES   1000
#define PERIOD_MS   100u

static void make_i2c_block(double t, uint8_t b[5], uint8_t counter)
{
    int16_t temp = (int16_t)lround(2300 + 300 * sin(t / 20.0));
    uint16_t hum = (uint16_t)lround(4500 + 800 * sin(t / 35.0));
    b[0] = (uint8_t)((uint16_t)temp >> 8);
    b[1] = (uint8_t)temp;
    b[2] = (uint8_t)(hum >> 8);
    b[3] = (uint8_t)hum;
    b[4] = counter;
}

static void make_spi_frame(double t, uint8_t f[9], uint8_t seq)
{
    int16_t ax = (int16_t)lround(50 * sin(t * 2.0));
    int16_t ay = (int16_t)lround(1000 * sin(t / 4.0));
    int16_t az = (int16_t)lround(1000 * cos(t / 4.0));
    f[0] = VSC_SPI_HEADER;
    f[1] = seq;
    f[2] = (uint8_t)((uint16_t)ax >> 8); f[3] = (uint8_t)ax;
    f[4] = (uint8_t)((uint16_t)ay >> 8); f[5] = (uint8_t)ay;
    f[6] = (uint8_t)((uint16_t)az >> 8); f[7] = (uint8_t)az;
    f[8] = vsc_xor(f, 8);
}

/* Master samples on the wrong edge: it sees each bit one clock early, so
 * the whole byte stream is shifted left by one bit (MISO idles high). */
static void shift_left_one_bit(uint8_t f[9])
{
    for (int i = 0; i < 9; i++) {
        uint8_t next_msb = (i < 8) ? (uint8_t)(f[i + 1] >> 7) : 1u;
        f[i] = (uint8_t)((f[i] << 1) | next_msb);
    }
}

static void report(sensor_health_t *h, int ok, const char *why)
{
    health_event_t ev = health_report(h, ok != 0);
    if (ev == HEALTH_WENT_ONLINE) {
        printf("[info] %s sensor ONLINE\n", h->name);
    } else if (ev == HEALTH_WENT_OFFLINE) {
        printf("[warn] %s sensor OFFLINE after %u errors (%s)\n", h->name,
               h->consecutive_fail, why);
    }
}

int main(void)
{
    sensor_health_t i2c, spi;
    health_init(&i2c, "i2c", 3, 20);
    health_init(&spi, "spi", 3, 20);

    uint8_t counter = 0, seq = 0;
    unsigned header_err = 0, checksum_err = 0;
    char line[TELEMETRY_LINE_MAX];

    for (int n = 0; n < N_SAMPLES; n++) {
        double t = n * PERIOD_MS / 1000.0;
        telemetry_sample_t s;
        memset(&s, 0, sizeof s);
        s.t_ms = (uint32_t)n * PERIOD_MS;

        /* ADC part is not simulated (needs real analog input). */
        s.adc_valid = false;

        /* I2C: the simulated sensor updates its registers every 500 ms. */
        if (n % 5 == 0) {
            counter++;
        }
        if (health_should_try(&i2c, 1)) {
            int unplugged = (n >= 600 && n < 660);
            uint8_t blk[5];
            make_i2c_block(t, blk, counter);
            vsc_status_t st = unplugged ? VSC_ERR_ARG
                                        : vsc_decode_i2c(blk, sizeof blk, &s.i2c);
            report(&i2c, st == VSC_OK, unplugged ? "NACK" : vsc_status_str(st));
        } else {
            i2c.last_ok = false;
        }
        s.i2c_valid = i2c.last_ok;

        /* SPI */
        if (health_should_try(&spi, 1)) {
            uint8_t f[9];
            if (n == 800) {
                seq++; /* slave missed one transaction */
            }
            make_spi_frame(t, f, seq++);
            if (n >= 300 && n < 350) {
                shift_left_one_bit(f);
            }
            vsc_status_t st = vsc_decode_spi(f, sizeof f, &s.spi);
            if (st == VSC_ERR_HEADER) header_err++;
            if (st == VSC_ERR_CHECKSUM) checksum_err++;
            report(&spi, st == VSC_OK, vsc_status_str(st));
        } else {
            spi.last_ok = false;
        }
        s.spi_valid = spi.last_ok;

        if (tlm_format(line, sizeof line, TLM_JSON, &s) > 0) {
            fputs(line, stdout);
        }
    }
    fprintf(stderr, "spi header errors=%u checksum errors=%u, i2c err=%lu, spi err=%lu\n",
            header_err, checksum_err, (unsigned long)i2c.err_count,
            (unsigned long)spi.err_count);
    return 0;
}

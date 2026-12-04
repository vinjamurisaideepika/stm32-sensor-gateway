/*
 * Length of one telemetry line in each format, and how long it blocks the
 * main loop when sent with a blocking UART write at 115200 8N1
 * (10 bits per character).
 */
#include <stdio.h>
#include <string.h>
#include "app/telemetry.h"

int main(void)
{
    telemetry_sample_t s;
    memset(&s, 0, sizeof s);
    s.t_ms = 123456;
    s.adc_valid = s.i2c_valid = s.spi_valid = true;
    s.vdda_mv = 3301; s.mcu_temp_cdeg = 3125; s.diode_mv = 612;
    s.diode_temp_cdeg = 2500; s.divider_mv = 1650;
    s.i2c.temp_cdeg = 2310; s.i2c.humidity_cpct = 4520; s.i2c.counter = 17;
    s.spi.seq = 42; s.spi.ax_mg = 12; s.spi.ay_mg = -980; s.spi.az_mg = 150;

    char buf[TELEMETRY_LINE_MAX];
    printf("format  chars  uart_time_at_115200\n");
    for (int f = 0; f < 3; f++) {
        size_t n = tlm_format(buf, sizeof buf, (tlm_format_t)f, &s);
        printf("%-6s  %5zu  %6.2f ms\n", tlm_format_name((tlm_format_t)f), n,
               (double)n * 10.0 / 115200.0 * 1000.0);
    }
    return 0;
}

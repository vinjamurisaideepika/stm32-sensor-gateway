#include "test_framework.h"
#include "app/telemetry.h"

static telemetry_sample_t sample(void)
{
    telemetry_sample_t s = {0};
    s.t_ms = 1200;
    s.adc_valid = true;
    s.vdda_mv = 3301;
    s.mcu_temp_cdeg = 3125;
    s.diode_mv = 612;
    s.diode_temp_cdeg = -5;
    s.divider_mv = 1650;
    s.i2c_valid = true;
    s.i2c.temp_cdeg = 2310;
    s.i2c.humidity_cpct = 4520;
    s.i2c.counter = 17;
    s.spi_valid = true;
    s.spi.seq = 42;
    s.spi.ax_mg = 12;
    s.spi.ay_mg = -980;
    s.spi.az_mg = 150;
    return s;
}

static void test_json_all_valid(void)
{
    char buf[TELEMETRY_LINE_MAX];
    telemetry_sample_t s = sample();
    size_t n = tlm_format(buf, sizeof buf, TLM_JSON, &s);
    EXPECT_EQ_STR("{\"t_ms\":1200,\"vdda_mv\":3301,\"mcu_c\":31.25,\"diode_mv\":612,"
                  "\"diode_c\":-0.05,\"div_mv\":1650,\"i2c_t_c\":23.10,\"i2c_rh\":45.20,"
                  "\"i2c_cnt\":17,\"spi_seq\":42,\"ax_mg\":12,\"ay_mg\":-980,\"az_mg\":150}\r\n",
                  buf);
    EXPECT_EQ_INT(strlen(buf), n);
}

static void test_json_offline_sensors_are_null(void)
{
    char buf[TELEMETRY_LINE_MAX];
    telemetry_sample_t s = sample();
    s.i2c_valid = false;
    s.spi_valid = false;
    tlm_format(buf, sizeof buf, TLM_JSON, &s);
    EXPECT_TRUE(strstr(buf, "\"i2c_t_c\":null,\"i2c_rh\":null,\"i2c_cnt\":null") != NULL);
    EXPECT_TRUE(strstr(buf, "\"az_mg\":null}") != NULL);
}

/* Every CSV row must have exactly as many columns as the header,
 * whichever sensors are offline - otherwise pandas/Excel shift columns. */
static int count_commas(const char *s)
{
    int n = 0;
    for (; *s; s++) n += (*s == ',');
    return n;
}

static void test_csv_column_count_stable(void)
{
    char buf[TELEMETRY_LINE_MAX];
    int header = count_commas(tlm_csv_header());
    telemetry_sample_t s = sample();
    for (int mask = 0; mask < 8; mask++) {
        s.adc_valid = (mask & 1) != 0;
        s.i2c_valid = (mask & 2) != 0;
        s.spi_valid = (mask & 4) != 0;
        tlm_format(buf, sizeof buf, TLM_CSV, &s);
        EXPECT_EQ_INT(header, count_commas(buf));
    }
}

static void test_text_contains_values(void)
{
    char buf[TELEMETRY_LINE_MAX];
    telemetry_sample_t s = sample();
    s.spi_valid = false;
    tlm_format(buf, sizeof buf, TLM_TEXT, &s);
    EXPECT_TRUE(strstr(buf, "[1200 ms]") != NULL);
    EXPECT_TRUE(strstr(buf, "T=23.10C RH=45.20%") != NULL);
    EXPECT_TRUE(strstr(buf, "SPI offline") != NULL);
}

static void test_overflow_reports_zero(void)
{
    char buf[40];
    telemetry_sample_t s = sample();
    EXPECT_EQ_INT(0, tlm_format(buf, sizeof buf, TLM_JSON, &s));
    EXPECT_EQ_INT(sizeof buf - 1, strlen(buf)); /* truncated, NUL-terminated */
}

static void test_worst_case_fits(void)
{
    char buf[TELEMETRY_LINE_MAX];
    telemetry_sample_t s = sample();
    s.t_ms = 0xFFFFFFFFu >> 1;
    s.mcu_temp_cdeg = -2147483647 - 1;
    s.diode_temp_cdeg = -2147483647 - 1;
    s.i2c.temp_cdeg = -32768;
    s.spi.ax_mg = s.spi.ay_mg = s.spi.az_mg = -32768;
    s.vdda_mv = s.diode_mv = s.divider_mv = 65535;
    for (int f = 0; f < 3; f++) {
        EXPECT_TRUE(tlm_format(buf, sizeof buf, (tlm_format_t)f, &s) > 0);
    }
}

void suite_telemetry(void)
{
    printf("telemetry\n");
    RUN_TEST(test_json_all_valid);
    RUN_TEST(test_json_offline_sensors_are_null);
    RUN_TEST(test_csv_column_count_stable);
    RUN_TEST(test_text_contains_values);
    RUN_TEST(test_overflow_reports_zero);
    RUN_TEST(test_worst_case_fits);
}

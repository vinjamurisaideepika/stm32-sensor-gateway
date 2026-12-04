#include "test_framework.h"
#include "app/adc_math.h"
#include <stdint.h>

/* Plausible factory calibration values. Every chip has its own, so the
 * tests check the maths, not specific numbers from one board. */
#define VREFINT_CAL 1500u
#define TS_CAL1     940u
#define TS_CAL2     1200u

static void test_vdda_nominal(void)
{
    /* Same raw value as during calibration -> exactly 3.3 V. */
    EXPECT_EQ_INT(3300, adcm_vdda_mv(VREFINT_CAL, VREFINT_CAL));
}

static void test_vdda_low_supply_reads_higher_raw(void)
{
    /* VDDA = 3.0 V -> VREFINT occupies a bigger part of full scale. */
    uint16_t raw = (uint16_t)(VREFINT_CAL * 3300u / 3000u);
    EXPECT_EQ_INT(3000, adcm_vdda_mv(VREFINT_CAL, raw));
}

static void test_vdda_zero_raw_is_error(void)
{
    EXPECT_EQ_INT(0, adcm_vdda_mv(VREFINT_CAL, 0));
}

static void test_raw_to_mv(void)
{
    EXPECT_EQ_INT(0, adcm_raw_to_mv(0, 3300));
    EXPECT_EQ_INT(3300, adcm_raw_to_mv(4095, 3300));
    EXPECT_EQ_INT(1649, adcm_raw_to_mv(2047, 3300)); /* divider midpoint */
}

static void test_mcu_temp_at_calibration_points(void)
{
    EXPECT_EQ_INT(3000, adcm_mcu_temp_cdeg(TS_CAL1, 3300, TS_CAL1, TS_CAL2));
    EXPECT_EQ_INT(11000, adcm_mcu_temp_cdeg(TS_CAL2, 3300, TS_CAL1, TS_CAL2));
}

static void test_mcu_temp_interpolates(void)
{
    uint16_t mid = (TS_CAL1 + TS_CAL2) / 2u; /* halfway -> 70 C */
    EXPECT_EQ_INT(7000, adcm_mcu_temp_cdeg(mid, 3300, TS_CAL1, TS_CAL2));
}

/* Regression: without rescaling to the 3.3 V calibration, a board running
 * at 3.0 V reads ~10 C too hot. */
static void test_mcu_temp_compensates_vdda(void)
{
    uint16_t raw_at_3v0 = (uint16_t)(TS_CAL1 * 3300u / 3000u);
    int32_t t = adcm_mcu_temp_cdeg(raw_at_3v0, 3000, TS_CAL1, TS_CAL2);
    EXPECT_TRUE(t > 2950 && t < 3050);
}

static void test_mcu_temp_bad_calibration(void)
{
    EXPECT_EQ_INT(INT32_MIN, adcm_mcu_temp_cdeg(1000, 3300, 1200, 1200));
}

static void test_diode_temp(void)
{
    EXPECT_EQ_INT(2500, adcm_diode_temp_cdeg(600, 2500, 600));
    /* Forward voltage falls 2 mV per +1 C */
    EXPECT_EQ_INT(3000, adcm_diode_temp_cdeg(600, 2500, 590));
    EXPECT_EQ_INT(2000, adcm_diode_temp_cdeg(600, 2500, 610));
    EXPECT_EQ_INT(2550, adcm_diode_temp_cdeg(600, 2500, 599)); /* 1 mV = 0.5 C */
}

void suite_adc_math(void)
{
    printf("adc_math\n");
    RUN_TEST(test_vdda_nominal);
    RUN_TEST(test_vdda_low_supply_reads_higher_raw);
    RUN_TEST(test_vdda_zero_raw_is_error);
    RUN_TEST(test_raw_to_mv);
    RUN_TEST(test_mcu_temp_at_calibration_points);
    RUN_TEST(test_mcu_temp_interpolates);
    RUN_TEST(test_mcu_temp_compensates_vdda);
    RUN_TEST(test_mcu_temp_bad_calibration);
    RUN_TEST(test_diode_temp);
}

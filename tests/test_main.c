/* Test runner: every suite registers its tests here. */
#include "test_framework.h"

int g_tests_run, g_tests_failed, g_current_failed;

void suite_ring_buffer(void);
void suite_fixed_point(void);
void suite_adc_math(void);
void suite_vsensor_codec(void);
void suite_sensor_health(void);
void suite_telemetry(void);
void suite_fault_decode(void);

int main(void)
{
    suite_ring_buffer();
    suite_fixed_point();
    suite_adc_math();
    suite_vsensor_codec();
    suite_sensor_health();
    suite_telemetry();
    suite_fault_decode();
    printf("\n%d tests, %d failed\n", g_tests_run, g_tests_failed);
    return g_tests_failed == 0 ? 0 : 1;
}

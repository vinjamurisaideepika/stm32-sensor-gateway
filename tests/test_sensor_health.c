#include "test_framework.h"
#include "app/sensor_health.h"

static void test_starts_offline_and_tries_immediately(void)
{
    sensor_health_t h;
    health_init(&h, "x", 3, 20);
    EXPECT_EQ_INT(SENSOR_OFFLINE, h.state);
    EXPECT_TRUE(health_should_try(&h, 1));
}

static void test_first_success_goes_online(void)
{
    sensor_health_t h;
    health_init(&h, "x", 3, 20);
    EXPECT_EQ_INT(HEALTH_WENT_ONLINE, health_report(&h, true));
    EXPECT_EQ_INT(SENSOR_ONLINE, h.state);
    EXPECT_EQ_INT(HEALTH_NO_CHANGE, health_report(&h, true));
}

/* Hysteresis: one glitch must not flap the sensor offline. */
static void test_single_glitch_stays_online(void)
{
    sensor_health_t h;
    health_init(&h, "x", 3, 20);
    health_report(&h, true);
    EXPECT_EQ_INT(HEALTH_NO_CHANGE, health_report(&h, false));
    EXPECT_EQ_INT(HEALTH_NO_CHANGE, health_report(&h, false));
    EXPECT_EQ_INT(SENSOR_ONLINE, h.state);
    EXPECT_FALSE(h.last_ok);
    health_report(&h, true); /* resets the consecutive counter */
    EXPECT_EQ_INT(HEALTH_NO_CHANGE, health_report(&h, false));
    EXPECT_EQ_INT(HEALTH_NO_CHANGE, health_report(&h, false));
    EXPECT_EQ_INT(SENSOR_ONLINE, h.state);
}

static void test_threshold_failures_go_offline(void)
{
    sensor_health_t h;
    health_init(&h, "x", 3, 20);
    health_report(&h, true);
    health_report(&h, false);
    health_report(&h, false);
    EXPECT_EQ_INT(HEALTH_WENT_OFFLINE, health_report(&h, false));
    EXPECT_EQ_INT(SENSOR_OFFLINE, h.state);
    EXPECT_EQ_INT(3, h.err_count);
}

static void test_offline_retry_period(void)
{
    sensor_health_t h;
    health_init(&h, "x", 1, 20);
    health_report(&h, false);           /* still offline, arms retry */
    EXPECT_FALSE(health_should_try(&h, 10));
    EXPECT_FALSE(health_should_try(&h, 9));
    EXPECT_TRUE(health_should_try(&h, 1)); /* 20 ticks elapsed */
    health_report(&h, false);
    EXPECT_FALSE(health_should_try(&h, 5));
    EXPECT_TRUE(health_should_try(&h, 100)); /* a long gap counts too */
}

static void test_zero_threshold_is_clamped(void)
{
    sensor_health_t h;
    health_init(&h, "x", 0, 20);
    health_report(&h, true);
    EXPECT_EQ_INT(HEALTH_WENT_OFFLINE, health_report(&h, false));
}

void suite_sensor_health(void)
{
    printf("sensor_health\n");
    RUN_TEST(test_starts_offline_and_tries_immediately);
    RUN_TEST(test_first_success_goes_online);
    RUN_TEST(test_single_glitch_stays_online);
    RUN_TEST(test_threshold_failures_go_offline);
    RUN_TEST(test_offline_retry_period);
    RUN_TEST(test_zero_threshold_is_clamped);
}

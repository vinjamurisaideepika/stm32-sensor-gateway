/**
 * @file    sensor_health.c
 * @brief   Sensor health state machine with hysteresis and retry back-off.
 */
#include "app/sensor_health.h"
#include <stddef.h>

void health_init(sensor_health_t *h, const char *name,
                 uint8_t fail_threshold, uint32_t retry_ticks)
{
    h->name             = name;
    h->state            = SENSOR_OFFLINE; /* proven online by the first good read */
    h->last_ok          = false;
    h->consecutive_fail = 0;
    h->fail_threshold   = (fail_threshold == 0u) ? 1u : fail_threshold;
    h->retry_ticks      = retry_ticks;
    h->retry_in         = 0;              /* try immediately */
    h->ok_count         = 0;
    h->err_count        = 0;
}

health_event_t health_report(sensor_health_t *h, bool ok)
{
    h->last_ok = ok;
    if (ok) {
        h->ok_count++;
        h->consecutive_fail = 0;
        if (h->state == SENSOR_OFFLINE) {
            h->state = SENSOR_ONLINE;
            return HEALTH_WENT_ONLINE;
        }
        return HEALTH_NO_CHANGE;
    }

    h->err_count++;
    if (h->consecutive_fail < UINT8_MAX) {
        h->consecutive_fail++;
    }
    if (h->state == SENSOR_ONLINE) {
        if (h->consecutive_fail >= h->fail_threshold) {
            h->state    = SENSOR_OFFLINE;
            h->retry_in = h->retry_ticks;
            return HEALTH_WENT_OFFLINE;
        }
        return HEALTH_NO_CHANGE;
    }
    h->retry_in = h->retry_ticks; /* still offline: wait for the next retry */
    return HEALTH_NO_CHANGE;
}

bool health_should_try(sensor_health_t *h, uint32_t elapsed_ticks)
{
    if (h->state == SENSOR_ONLINE) {
        return true;
    }
    if (h->retry_in > elapsed_ticks) {
        h->retry_in -= elapsed_ticks;
        return false;
    }
    h->retry_in = 0;
    return true;
}

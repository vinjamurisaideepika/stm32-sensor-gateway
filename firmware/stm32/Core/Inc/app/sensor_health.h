/**
 * @file    sensor_health.h
 * @brief   Per-sensor health state machine (pure C, unit-tested on the host).
 *
 *            ok                       fail x N (consecutive)
 *   OFFLINE ----> ONLINE   ONLINE ---------------------------> OFFLINE
 *
 * - A single glitch does not take a sensor offline: it needs
 *   `fail_threshold` consecutive failures (hysteresis).
 * - An OFFLINE sensor is only retried every `retry_ticks`, so an unplugged
 *   device does not stall the main loop with timeouts on every sample.
 */
#ifndef APP_SENSOR_HEALTH_H
#define APP_SENSOR_HEALTH_H

#include <stdbool.h>
#include <stdint.h>

typedef enum { SENSOR_OFFLINE = 0, SENSOR_ONLINE } sensor_state_t;

typedef enum {
    HEALTH_NO_CHANGE = 0,
    HEALTH_WENT_ONLINE,
    HEALTH_WENT_OFFLINE
} health_event_t;

typedef struct {
    const char    *name;
    sensor_state_t state;
    bool           last_ok;          /* result of the most recent read    */
    uint8_t        consecutive_fail;
    uint8_t        fail_threshold;
    uint32_t       retry_ticks;
    uint32_t       retry_in;         /* ticks until next retry (offline)  */
    uint32_t       ok_count;
    uint32_t       err_count;
} sensor_health_t;

void           health_init(sensor_health_t *h, const char *name,
                           uint8_t fail_threshold, uint32_t retry_ticks);
health_event_t health_report(sensor_health_t *h, bool ok);
bool           health_should_try(sensor_health_t *h, uint32_t elapsed_ticks);

#endif /* APP_SENSOR_HEALTH_H */

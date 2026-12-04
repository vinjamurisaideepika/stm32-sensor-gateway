/**
 * @file    telemetry.h
 * @brief   Formats one gateway sample as TEXT, CSV or JSON into a buffer.
 *
 * The gateway output is the contract with the host side
 * (tools/host/gateway_bridge.py), so the formatting lives in pure C and is
 * unit-tested: a missing comma here would silently break the host parser.
 *
 * JSON line example (one object per line, offline sensors are null):
 *   {"t_ms":1200,"vdda_mv":3301,"mcu_c":31.25,"diode_mv":612,"diode_c":25.00,
 *    "div_mv":1650,"i2c_t_c":23.10,"i2c_rh":45.20,"i2c_cnt":17,
 *    "spi_seq":42,"ax_mg":12,"ay_mg":-980,"az_mg":150}
 */
#ifndef APP_TELEMETRY_H
#define APP_TELEMETRY_H

#include "app/vsensor_codec.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define TELEMETRY_LINE_MAX 256u

typedef enum { TLM_TEXT = 0, TLM_CSV, TLM_JSON } tlm_format_t;

typedef struct {
    uint32_t           t_ms;
    bool               adc_valid;
    uint16_t           vdda_mv;
    int32_t            mcu_temp_cdeg;
    uint16_t           diode_mv;
    int32_t            diode_temp_cdeg;
    uint16_t           divider_mv;
    bool               i2c_valid;
    vsensor_i2c_data_t i2c;
    bool               spi_valid;
    vsensor_spi_data_t spi;
} telemetry_sample_t;

/**
 * Format `s` as one line terminated by "\r\n".
 * Returns the line length, or 0 if it did not fit into `len` bytes
 * (the buffer then holds a truncated but NUL-terminated string).
 */
size_t tlm_format(char *buf, size_t len, tlm_format_t fmt, const telemetry_sample_t *s);

/** CSV header matching tlm_format(..., TLM_CSV, ...). */
const char *tlm_csv_header(void);

const char *tlm_format_name(tlm_format_t fmt);

#endif /* APP_TELEMETRY_H */

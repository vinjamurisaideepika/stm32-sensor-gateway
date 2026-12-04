/**
 * @file    fixed_point.h
 * @brief   Fixed-point helpers. The firmware never uses float in printf:
 *          values are kept as "centi" integers (2534 = 25.34).
 *
 * Pure C, no HAL: compiled into the firmware AND into the host unit tests.
 */
#ifndef APP_FIXED_POINT_H
#define APP_FIXED_POINT_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/**
 * Write a centi-value as text ("-4.05", "25.34") into buf.
 * Always NUL-terminates when len > 0. Returns the number of characters the
 * full text needs (like snprintf), so a return value >= len means truncation.
 */
size_t fp_format_centi(char *buf, size_t len, int32_t centi);

/**
 * Parse "23", "23.5", "-4.25" or "+7" into centi units.
 * Rejects empty strings, trailing garbage and more than 2 decimals.
 * Range: |value| <= 20 000 000.00 to keep the result inside int32.
 */
bool fp_parse_centi(const char *s, int32_t *out);

#endif /* APP_FIXED_POINT_H */

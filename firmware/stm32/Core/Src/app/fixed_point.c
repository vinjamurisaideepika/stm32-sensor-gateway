/**
 * @file    fixed_point.c
 * @brief   Fixed-point formatting / parsing without float or snprintf.
 */
#include "app/fixed_point.h"

#define FP_PARSE_MAX_WHOLE 20000000L

size_t fp_format_centi(char *buf, size_t len, int32_t centi)
{
    char tmp[16];
    size_t n = 0;
    /* Work in uint32 so INT32_MIN does not overflow when negated. */
    uint32_t mag = (centi < 0) ? (uint32_t)(-(centi + 1)) + 1u : (uint32_t)centi;
    uint32_t whole = mag / 100u;
    uint32_t frac  = mag % 100u;

    /* Digits are produced in reverse order, then copied out. */
    tmp[n++] = (char)('0' + frac % 10u);
    tmp[n++] = (char)('0' + frac / 10u);
    tmp[n++] = '.';
    do {
        tmp[n++] = (char)('0' + whole % 10u);
        whole /= 10u;
    } while (whole != 0u);
    if (centi < 0) {
        tmp[n++] = '-';
    }

    if (len > 0u) {
        size_t i;
        for (i = 0; i < n && i < len - 1u; i++) {
            buf[i] = tmp[n - 1u - i];
        }
        buf[i] = '\0';
    }
    return n;
}

bool fp_parse_centi(const char *s, int32_t *out)
{
    int32_t sign = 1;
    int32_t whole = 0;
    int32_t frac = 0;
    int digits = 0;

    if (s == NULL || out == NULL) {
        return false;
    }
    if (*s == '-' || *s == '+') {
        sign = (*s == '-') ? -1 : 1;
        s++;
    }
    while (*s >= '0' && *s <= '9') {
        whole = whole * 10 + (*s++ - '0');
        digits++;
        if (whole > FP_PARSE_MAX_WHOLE) {
            return false;
        }
    }
    if (*s == '.') {
        int frac_digits = 0;
        s++;
        while (*s >= '0' && *s <= '9') {
            if (frac_digits == 2) {
                return false; /* more precision than we can store */
            }
            frac = frac * 10 + (*s++ - '0');
            frac_digits++;
            digits++;
        }
        if (frac_digits == 1) {
            frac *= 10;
        }
    }
    if (digits == 0 || *s != '\0') {
        return false;
    }
    *out = sign * (whole * 100 + frac);
    return true;
}

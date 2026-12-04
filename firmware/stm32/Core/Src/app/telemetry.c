/**
 * @file    telemetry.c
 * @brief   Bounded, allocation-free line formatting (no printf, no float).
 */
#include "app/telemetry.h"
#include "app/fixed_point.h"

/* Small "string builder" that never writes past the end and remembers
 * whether anything was cut off. */
typedef struct {
    char  *buf;
    size_t len;
    size_t pos;
    bool   overflow;
} sb_t;

static void sb_char(sb_t *b, char c)
{
    if (b->pos + 1u < b->len) {
        b->buf[b->pos++] = c;
        b->buf[b->pos]   = '\0';
    } else {
        b->overflow = true;
    }
}

static void sb_str(sb_t *b, const char *s)
{
    while (*s != '\0') {
        sb_char(b, *s++);
    }
}

static void sb_int(sb_t *b, int32_t v)
{
    char tmp[12];
    size_t n = 0;
    uint32_t mag = (v < 0) ? (uint32_t)(-(v + 1)) + 1u : (uint32_t)v;
    do {
        tmp[n++] = (char)('0' + mag % 10u);
        mag /= 10u;
    } while (mag != 0u);
    if (v < 0) {
        sb_char(b, '-');
    }
    while (n > 0u) {
        sb_char(b, tmp[--n]);
    }
}

static void sb_centi(sb_t *b, int32_t v)
{
    char tmp[16];
    (void)fp_format_centi(tmp, sizeof tmp, v);
    sb_str(b, tmp);
}

/* JSON key helper: writes ,"key": (comma omitted for the first key) */
static void sb_key(sb_t *b, const char *key, bool first)
{
    if (!first) {
        sb_char(b, ',');
    }
    sb_char(b, '"');
    sb_str(b, key);
    sb_str(b, "\":");
}

static void fmt_json(sb_t *b, const telemetry_sample_t *s)
{
    sb_char(b, '{');
    sb_key(b, "t_ms", true);
    sb_int(b, (int32_t)s->t_ms);

    sb_key(b, "vdda_mv", false);
    if (s->adc_valid) { sb_int(b, s->vdda_mv); } else { sb_str(b, "null"); }
    sb_key(b, "mcu_c", false);
    if (s->adc_valid) { sb_centi(b, s->mcu_temp_cdeg); } else { sb_str(b, "null"); }
    sb_key(b, "diode_mv", false);
    if (s->adc_valid) { sb_int(b, s->diode_mv); } else { sb_str(b, "null"); }
    sb_key(b, "diode_c", false);
    if (s->adc_valid) { sb_centi(b, s->diode_temp_cdeg); } else { sb_str(b, "null"); }
    sb_key(b, "div_mv", false);
    if (s->adc_valid) { sb_int(b, s->divider_mv); } else { sb_str(b, "null"); }

    sb_key(b, "i2c_t_c", false);
    if (s->i2c_valid) { sb_centi(b, s->i2c.temp_cdeg); } else { sb_str(b, "null"); }
    sb_key(b, "i2c_rh", false);
    if (s->i2c_valid) { sb_centi(b, s->i2c.humidity_cpct); } else { sb_str(b, "null"); }
    sb_key(b, "i2c_cnt", false);
    if (s->i2c_valid) { sb_int(b, s->i2c.counter); } else { sb_str(b, "null"); }

    sb_key(b, "spi_seq", false);
    if (s->spi_valid) { sb_int(b, s->spi.seq); } else { sb_str(b, "null"); }
    sb_key(b, "ax_mg", false);
    if (s->spi_valid) { sb_int(b, s->spi.ax_mg); } else { sb_str(b, "null"); }
    sb_key(b, "ay_mg", false);
    if (s->spi_valid) { sb_int(b, s->spi.ay_mg); } else { sb_str(b, "null"); }
    sb_key(b, "az_mg", false);
    if (s->spi_valid) { sb_int(b, s->spi.az_mg); } else { sb_str(b, "null"); }
    sb_char(b, '}');
}

static void fmt_csv(sb_t *b, const telemetry_sample_t *s)
{
    sb_int(b, (int32_t)s->t_ms);
    sb_char(b, ',');
    if (s->adc_valid) {
        sb_int(b, s->vdda_mv);          sb_char(b, ',');
        sb_centi(b, s->mcu_temp_cdeg);  sb_char(b, ',');
        sb_int(b, s->diode_mv);         sb_char(b, ',');
        sb_centi(b, s->diode_temp_cdeg); sb_char(b, ',');
        sb_int(b, s->divider_mv);       sb_char(b, ',');
    } else {
        sb_str(b, ",,,,,");
    }
    if (s->i2c_valid) {
        sb_centi(b, s->i2c.temp_cdeg);     sb_char(b, ',');
        sb_centi(b, s->i2c.humidity_cpct); sb_char(b, ',');
        sb_int(b, s->i2c.counter);         sb_char(b, ',');
    } else {
        sb_str(b, ",,,");
    }
    if (s->spi_valid) {
        sb_int(b, s->spi.seq);   sb_char(b, ',');
        sb_int(b, s->spi.ax_mg); sb_char(b, ',');
        sb_int(b, s->spi.ay_mg); sb_char(b, ',');
        sb_int(b, s->spi.az_mg);
    } else {
        sb_str(b, ",,,");
    }
}

static void fmt_text(sb_t *b, const telemetry_sample_t *s)
{
    sb_char(b, '[');
    sb_int(b, (int32_t)s->t_ms);
    sb_str(b, " ms]");
    if (s->adc_valid) {
        sb_str(b, " ADC vdda=");  sb_int(b, s->vdda_mv);
        sb_str(b, "mV mcu=");     sb_centi(b, s->mcu_temp_cdeg);
        sb_str(b, "C diode=");    sb_int(b, s->diode_mv);
        sb_char(b, '/');          sb_centi(b, s->diode_temp_cdeg);
        sb_str(b, "C div=");      sb_int(b, s->divider_mv);
        sb_str(b, "mV");
    } else {
        sb_str(b, " ADC error");
    }
    if (s->i2c_valid) {
        sb_str(b, " | I2C T=");  sb_centi(b, s->i2c.temp_cdeg);
        sb_str(b, "C RH=");      sb_centi(b, s->i2c.humidity_cpct);
        sb_str(b, "% #");        sb_int(b, s->i2c.counter);
    } else {
        sb_str(b, " | I2C offline");
    }
    if (s->spi_valid) {
        sb_str(b, " | SPI a=(");  sb_int(b, s->spi.ax_mg);
        sb_char(b, ',');          sb_int(b, s->spi.ay_mg);
        sb_char(b, ',');          sb_int(b, s->spi.az_mg);
        sb_str(b, ")mg #");       sb_int(b, s->spi.seq);
    } else {
        sb_str(b, " | SPI offline");
    }
}

size_t tlm_format(char *buf, size_t len, tlm_format_t fmt, const telemetry_sample_t *s)
{
    if (buf == NULL || len == 0u || s == NULL) {
        return 0;
    }
    sb_t b = { buf, len, 0, false };
    buf[0] = '\0';
    switch (fmt) {
    case TLM_JSON: fmt_json(&b, s); break;
    case TLM_CSV:  fmt_csv(&b, s);  break;
    case TLM_TEXT:
    default:       fmt_text(&b, s); break;
    }
    sb_str(&b, "\r\n");
    return b.overflow ? 0u : b.pos;
}

const char *tlm_csv_header(void)
{
    return "t_ms,vdda_mv,mcu_c,diode_mv,diode_c,div_mv,"
           "i2c_t_c,i2c_rh,i2c_cnt,spi_seq,ax_mg,ay_mg,az_mg\r\n";
}

const char *tlm_format_name(tlm_format_t fmt)
{
    switch (fmt) {
    case TLM_CSV:  return "csv";
    case TLM_JSON: return "json";
    default:       return "text";
    }
}

/**
 * @file    adc_math.c
 * @brief   Integer conversions for the ADC driver. No HAL, no floats.
 */
#include "app/adc_math.h"

uint16_t adcm_vdda_mv(uint16_t vrefint_cal, uint16_t raw_vref)
{
    if (raw_vref == 0u) {
        return 0u;
    }
    /* VREFINT is a fixed ~1.21 V. If VDDA sags, raw_vref rises:
     *   VDDA = 3.3 V * VREFINT_CAL / raw_vref                               */
    uint32_t mv = (ADCM_CAL_VDDA_MV * (uint32_t)vrefint_cal) / raw_vref;
    return (mv > UINT16_MAX) ? UINT16_MAX : (uint16_t)mv;
}

uint16_t adcm_raw_to_mv(uint16_t raw, uint16_t vdda_mv)
{
    return (uint16_t)(((uint32_t)raw * vdda_mv) / ADCM_FULL_SCALE);
}

int32_t adcm_mcu_temp_cdeg(uint16_t raw_ts, uint16_t vdda_mv,
                           uint16_t ts_cal1, uint16_t ts_cal2)
{
    if (ts_cal2 <= ts_cal1) {
        return INT32_MIN;
    }
    int32_t ts_scaled = (int32_t)(((uint32_t)raw_ts * vdda_mv) / ADCM_CAL_VDDA_MV);
    int32_t span_cdeg = ADCM_TS_CAL2_CDEG - ADCM_TS_CAL1_CDEG;
    return ADCM_TS_CAL1_CDEG +
           ((ts_scaled - (int32_t)ts_cal1) * span_cdeg) / ((int32_t)ts_cal2 - (int32_t)ts_cal1);
}

int32_t adcm_diode_temp_cdeg(int32_t ref_mv, int32_t ref_cdeg, int32_t diode_mv)
{
    /* delta in uV * 100 (centi) / uV-per-degree */
    int32_t delta_uv = (ref_mv - diode_mv) * 1000;
    return ref_cdeg + (delta_uv * 100) / ADCM_DIODE_UV_PER_C;
}

/**
 * @file    adc_math.h
 * @brief   Pure integer maths behind drv_adc_sensors.c (unit-tested on the host).
 *
 * Units: millivolts (mV) and centi-degrees Celsius (cdeg, 2534 = 25.34 C).
 */
#ifndef APP_ADC_MATH_H
#define APP_ADC_MATH_H

#include <stdint.h>

#define ADCM_FULL_SCALE      4095u
#define ADCM_CAL_VDDA_MV     3300u /* factory calibration done at VDDA = 3.3 V */
#define ADCM_TS_CAL1_CDEG    3000  /* TS_CAL1 taken at 30 C                    */
#define ADCM_TS_CAL2_CDEG    11000 /* TS_CAL2 taken at 110 C                   */
#define ADCM_DIODE_UV_PER_C  2000  /* silicon diode: about -2 mV per +1 C      */

/** Real VDDA from the VREFINT reading. Returns 0 if raw_vref is 0. */
uint16_t adcm_vdda_mv(uint16_t vrefint_cal, uint16_t raw_vref);

/** Raw 12-bit code to millivolts for the given VDDA. */
uint16_t adcm_raw_to_mv(uint16_t raw, uint16_t vdda_mv);

/**
 * Internal temperature sensor: rescale the raw value to the 3.3 V factory
 * calibration, then interpolate linearly between TS_CAL1 and TS_CAL2.
 * Returns INT32_MIN if the calibration values are unusable (cal2 <= cal1).
 */
int32_t adcm_mcu_temp_cdeg(uint16_t raw_ts, uint16_t vdda_mv,
                           uint16_t ts_cal1, uint16_t ts_cal2);

/** Junction thermometer (diode-connected transistor):
 *  T = T_ref + (V_ref - V) / 2 mV per C. */
int32_t adcm_diode_temp_cdeg(int32_t ref_mv, int32_t ref_cdeg, int32_t diode_mv);

#endif /* APP_ADC_MATH_H */

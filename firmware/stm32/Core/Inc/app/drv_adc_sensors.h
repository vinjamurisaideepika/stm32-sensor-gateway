/**
 * @file    drv_adc_sensors.h
 * @brief   ADC driver: internal temperature sensor, VREFINT, a diode-connected
 *          NPN transistor as temperature sensor (PA0, biased by the PA4
 *          internal pull-up) and an auxiliary input (PA1, ADC self-test).
 *
 * All results are fixed-point integers (no floats needed in printf):
 *   - voltages in millivolts (mV)
 *   - temperatures in centi-degrees Celsius (2534 = 25.34 C)
 */
#ifndef APP_DRV_ADC_SENSORS_H
#define APP_DRV_ADC_SENSORS_H

#include "stm32f4xx_hal.h"
#include <stdint.h>

typedef struct {
    uint16_t vdda_mv;         /* real supply voltage, measured via VREFINT   */
    int32_t  mcu_temp_cdeg;   /* internal die temperature sensor             */
    uint16_t diode_mv;        /* base-emitter voltage of the transistor, PA0 */
    int32_t  diode_temp_cdeg; /* temperature estimated from diode_mv         */
    uint16_t aux_mv;      /* PA1: jumper to GND / 3V3 / a test signal     */
} adc_readings_t;

HAL_StatusTypeDef adc_sensors_init(ADC_HandleTypeDef *hadc);
HAL_StatusTypeDef adc_sensors_read(adc_readings_t *out);

/** Calibrate the diode: "right now the room is at temp_cdeg". */
void adc_sensors_calibrate_diode(int32_t room_temp_cdeg);

#endif /* APP_DRV_ADC_SENSORS_H */

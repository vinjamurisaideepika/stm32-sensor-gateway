/**
 * @file    drv_adc_sensors.c
 * @brief   ADC1 driver for the STM32F446RE.
 *
 * Channels used (all on ADC1):
 *   IN0  (PA0 / Arduino A0) : transistor B-E voltage -> temperature
 *   IN1  (PA1 / Arduino A1) : auxiliary input (jumper to GND/3V3 = self-test)
 *   VREFINT                 : internal 1.21 V reference -> real VDDA
 *   TEMPSENSOR              : internal die temperature sensor
 *
 * The ADC is configured in CubeMX for single conversion (no scan). We select
 * one channel, convert, read, and move on. Simple and easy to debug.
 */
#include "app/drv_adc_sensors.h"
#include "app/adc_math.h"

/* ---- Factory calibration values (STM32F446 datasheet DS10693, 6.3.22/23) */
#define GW_VREFINT_CAL ((const uint16_t *)0x1FFF7A2AU) /* raw @ VDDA=3.3V, 30 C */
#define GW_TS_CAL1     ((const uint16_t *)0x1FFF7A2CU) /* raw @ 30 C            */
#define GW_TS_CAL2     ((const uint16_t *)0x1FFF7A2EU) /* raw @ 110 C           */

#define ADC_TIMEOUT_MS 10U
#define OVERSAMPLE     8U /* average 8 samples to reduce noise */

static ADC_HandleTypeDef *s_hadc;

/* Diode calibration point: at s_diode_ref_cdeg the diode read s_diode_ref_mv */
static int32_t s_diode_ref_mv   = -1; /* -1 = not yet calibrated */
static int32_t s_diode_ref_cdeg = 2500;

/* Convert one channel and return the averaged raw value (0..4095). */
static HAL_StatusTypeDef read_channel(uint32_t channel, uint32_t sample_time,
                                      uint16_t *raw_out)
{
    ADC_ChannelConfTypeDef cfg = {0};
    cfg.Channel      = channel;
    cfg.Rank         = 1;
    cfg.SamplingTime = sample_time;
    if (HAL_ADC_ConfigChannel(s_hadc, &cfg) != HAL_OK) {
        return HAL_ERROR;
    }

    uint32_t sum = 0;
    for (uint32_t i = 0; i < OVERSAMPLE; i++) {
        if (HAL_ADC_Start(s_hadc) != HAL_OK) {
            return HAL_ERROR;
        }
        if (HAL_ADC_PollForConversion(s_hadc, ADC_TIMEOUT_MS) != HAL_OK) {
            HAL_ADC_Stop(s_hadc);
            return HAL_TIMEOUT;
        }
        sum += HAL_ADC_GetValue(s_hadc);
        HAL_ADC_Stop(s_hadc);
    }
    *raw_out = (uint16_t)(sum / OVERSAMPLE);
    return HAL_OK;
}

HAL_StatusTypeDef adc_sensors_init(ADC_HandleTypeDef *hadc)
{
    s_hadc = hadc;
    s_diode_ref_mv = -1;
    return (hadc != NULL) ? HAL_OK : HAL_ERROR;
}

void adc_sensors_calibrate_diode(int32_t room_temp_cdeg)
{
    adc_readings_t r;
    if (adc_sensors_read(&r) == HAL_OK) {
        s_diode_ref_mv   = r.diode_mv;
        s_diode_ref_cdeg = room_temp_cdeg;
    }
}

HAL_StatusTypeDef adc_sensors_read(adc_readings_t *out)
{
    uint16_t raw_vref, raw_ts, raw_diode, raw_aux;

    /* Internal channels get the specified sampling time (t_S >= 10 us for
     * the temperature sensor): 480 cycles at 21 MHz ADC clock = 22.9 us.
     * On my board 3 cycles read the same at room temperature (see Lab 6),
     * but only >= 10 us is covered by the datasheet accuracy. */
    if (read_channel(ADC_CHANNEL_VREFINT, ADC_SAMPLETIME_480CYCLES, &raw_vref) != HAL_OK ||
        read_channel(ADC_CHANNEL_TEMPSENSOR, ADC_SAMPLETIME_480CYCLES, &raw_ts) != HAL_OK ||
        read_channel(ADC_CHANNEL_0, ADC_SAMPLETIME_144CYCLES, &raw_diode) != HAL_OK ||
        read_channel(ADC_CHANNEL_1, ADC_SAMPLETIME_144CYCLES, &raw_aux) != HAL_OK) {
        return HAL_ERROR;
    }

    /* 1) Real VDDA from VREFINT (the USB 3.3 V rail is rarely exactly 3.3 V). */
    out->vdda_mv = adcm_vdda_mv(*GW_VREFINT_CAL, raw_vref);
    if (out->vdda_mv == 0u) {
        return HAL_ERROR;
    }

    /* 2) Internal temperature from the two factory calibration points. */
    out->mcu_temp_cdeg = adcm_mcu_temp_cdeg(raw_ts, out->vdda_mv, *GW_TS_CAL1, *GW_TS_CAL2);

    /* 3) Transistor and aux voltages, scaled with the measured VDDA. */
    out->diode_mv   = adcm_raw_to_mv(raw_diode, out->vdda_mv);
    out->aux_mv = adcm_raw_to_mv(raw_aux, out->vdda_mv);

    /* 4) Diode temperature. Until the user runs 'cal', the first reading
     *    is taken as 25.00 C. */
    if (s_diode_ref_mv < 0) {
        s_diode_ref_mv = out->diode_mv;
    }
    out->diode_temp_cdeg = adcm_diode_temp_cdeg(s_diode_ref_mv, s_diode_ref_cdeg, out->diode_mv);

    return HAL_OK;
}

/**
 * @file    drv_vsensor_i2c.c
 * @brief   I2C driver for the environment sensor (see drv_vsensor_i2c.h).
 *
 * HAL_I2C_Mem_Read() performs the classic sensor transaction:
 *   START, addr+W, register, REPEATED START, addr+R, data..., NACK, STOP
 * Capture it with the logic analyser to see every one of those pieces.
 */
#include "app/drv_vsensor_i2c.h"
#include "app/diag.h"
#include <stdio.h>

#define I2C_TIMEOUT_MS 20U
/* HAL wants the 7-bit address shifted left by one (R/W bit position). */
#define DEV_ADDR ((uint16_t)(VSENSOR_I2C_ADDR_7BIT << 1))
#define RECOVERY_HALF_PERIOD_US 5U /* 100 kHz bit-banged clock */

static I2C_HandleTypeDef  *s_hi2c;
static GPIO_TypeDef       *s_port;
static uint16_t            s_scl, s_sda;
static vsensor_i2c_stats_t s_stats;

static bool sda_is_low(void)
{
    /* IDR reflects the pin level even while the pin is in AF mode. */
    return HAL_GPIO_ReadPin(s_port, s_sda) == GPIO_PIN_RESET;
}

static void count_failure(HAL_StatusTypeDef st)
{
    s_stats.last_hal_error_code = s_hi2c->ErrorCode;
    if (st == HAL_BUSY) {
        s_stats.busy++;
    } else if (st == HAL_TIMEOUT) {
        s_stats.timeouts++;
    } else {
        s_stats.hal_errors++;
    }
}

HAL_StatusTypeDef vsensor_i2c_bus_recover(void)
{
    GPIO_InitTypeDef g = {0};

    s_stats.recoveries++;
    (void)HAL_I2C_DeInit(s_hi2c);

    /* 1) Take the pins away from the peripheral: open-drain GPIO, released. */
    HAL_GPIO_WritePin(s_port, s_scl | s_sda, GPIO_PIN_SET);
    g.Pin   = s_scl | s_sda;
    g.Mode  = GPIO_MODE_OUTPUT_OD;
    g.Pull  = GPIO_PULLUP; /* bus has only the internal pull-ups */
    g.Speed = GPIO_SPEED_FREQ_HIGH;
    HAL_GPIO_Init(s_port, &g);
    diag_delay_us(RECOVERY_HALF_PERIOD_US);

    /* 2) Clock SCL until the slave finishes its byte and releases SDA. */
    for (int i = 0; i < 9 && sda_is_low(); i++) {
        HAL_GPIO_WritePin(s_port, s_scl, GPIO_PIN_RESET);
        diag_delay_us(RECOVERY_HALF_PERIOD_US);
        HAL_GPIO_WritePin(s_port, s_scl, GPIO_PIN_SET);
        diag_delay_us(RECOVERY_HALF_PERIOD_US);
    }

    /* 3) STOP condition: SDA rises while SCL is high. */
    HAL_GPIO_WritePin(s_port, s_sda, GPIO_PIN_RESET);
    diag_delay_us(RECOVERY_HALF_PERIOD_US);
    HAL_GPIO_WritePin(s_port, s_scl, GPIO_PIN_SET);
    diag_delay_us(RECOVERY_HALF_PERIOD_US);
    HAL_GPIO_WritePin(s_port, s_sda, GPIO_PIN_SET);
    diag_delay_us(RECOVERY_HALF_PERIOD_US);
    bool released = !sda_is_low();

    /* 4) Software-reset the peripheral (clears a latched BUSY flag), then
     *    let HAL_I2C_Init() -> HAL_I2C_MspInit() give the pins back to AF4. */
    s_hi2c->Instance->CR1 |= I2C_CR1_SWRST;
    s_hi2c->Instance->CR1 &= ~I2C_CR1_SWRST;
    s_hi2c->State = HAL_I2C_STATE_RESET;
    HAL_StatusTypeDef st = HAL_I2C_Init(s_hi2c);

    printf("[i2c] bus recovery: SDA %s\r\n", released ? "released" : "STILL LOW");
    return (st == HAL_OK && released) ? HAL_OK : HAL_ERROR;
}

HAL_StatusTypeDef vsensor_i2c_init(I2C_HandleTypeDef *hi2c, GPIO_TypeDef *port,
                                   uint16_t scl_pin, uint16_t sda_pin)
{
    s_hi2c = hi2c;
    s_port = port;
    s_scl  = scl_pin;
    s_sda  = sda_pin;

    /* A reset in the middle of a transfer can leave the slave holding SDA. */
    if (sda_is_low()) {
        printf("[i2c] SDA held low at boot\r\n");
        (void)vsensor_i2c_bus_recover();
    }

    uint8_t who = 0;
    HAL_StatusTypeDef st = HAL_I2C_Mem_Read(s_hi2c, DEV_ADDR, VSENSOR_REG_WHO_AM_I,
                                            I2C_MEMADD_SIZE_8BIT, &who, 1, I2C_TIMEOUT_MS);
    if (st != HAL_OK) {
        count_failure(st);
        return st;
    }
    return (who == VSENSOR_WHO_AM_I_VAL) ? HAL_OK : HAL_ERROR;
}

HAL_StatusTypeDef vsensor_i2c_read(vsensor_i2c_data_t *out)
{
    uint8_t buf[VSC_I2C_BLOCK_LEN];
    s_stats.reads++;
    HAL_StatusTypeDef st = HAL_I2C_Mem_Read(s_hi2c, DEV_ADDR, VSENSOR_REG_DATA,
                                            I2C_MEMADD_SIZE_8BIT, buf, sizeof buf,
                                            I2C_TIMEOUT_MS);
    if (st != HAL_OK) {
        count_failure(st);
        /* BUSY that never clears, or a bus error with SDA stuck low: the
         * bus is locked up. Recover now so the next sample can succeed. */
        if (st == HAL_BUSY || ((s_hi2c->ErrorCode & HAL_I2C_ERROR_BERR) != 0u) || sda_is_low()) {
            (void)vsensor_i2c_bus_recover();
        }
        return st;
    }
    if (vsc_decode_i2c(buf, sizeof buf, out) != VSC_OK) {
        s_stats.range_errors++;
        return HAL_ERROR;
    }
    return HAL_OK;
}

const vsensor_i2c_stats_t *vsensor_i2c_stats(void)
{
    return &s_stats;
}

void i2c_bus_scan(I2C_HandleTypeDef *hi2c)
{
    printf("I2C scan:");
    int found = 0;
    for (uint16_t addr = 0x08; addr < 0x78; addr++) {
        if (HAL_I2C_IsDeviceReady(hi2c, (uint16_t)(addr << 1), 1, 5) == HAL_OK) {
            printf(" 0x%02X", addr);
            found++;
        }
    }
    printf(found ? "\r\n" : " no devices found\r\n");
}

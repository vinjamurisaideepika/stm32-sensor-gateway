/* main.h for the command-line build: same pin labels as the CubeMX project. */
#ifndef __MAIN_H
#define __MAIN_H
#include "stm32f4xx_hal.h"
void Error_Handler(void);
#define B1_Pin            GPIO_PIN_13
#define B1_GPIO_Port      GPIOC
#define B1_EXTI_IRQn      EXTI15_10_IRQn
#define LD2_Pin           GPIO_PIN_5
#define LD2_GPIO_Port     GPIOA
#define SPI2_CS_Pin       GPIO_PIN_12
#define SPI2_CS_GPIO_Port GPIOB
#define TS_BIAS_Pin       GPIO_PIN_4
#define TS_BIAS_GPIO_Port GPIOA
#endif

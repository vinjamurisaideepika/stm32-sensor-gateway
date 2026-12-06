# STM32CubeMX configuration (inside STM32CubeIDE)

For debugging in STM32CubeIDE I generate the project into `firmware/stm32/`
from the **NUCLEO-F446RE** board preset with all peripherals in their default
mode. The preset already provides USART2 (ST-LINK virtual COM port), LD2 (PA5)
and B1 (PC13). The settings below are the ones I change in the `.ioc` file.
Only my application code (`Core/{Inc,Src}/app/`) is committed; the generated
HAL and startup files are not. The command-line build in `tools/ci/`
configures exactly the same clocks, pins and peripherals in `Src/main.c`, so
both builds behave identically.

## Clock Configuration tab
* HCLK = **84 MHz** from the HSI through the PLL (M=16, N=336, P=4):
  SYSCLK 84 MHz, APB1 42 MHz, APB1 timer clock 84 MHz. I use the HSI
  so the clock does not depend on the 8 MHz MCO output of the ST-LINK.

## Pinout & Configuration tab

| Peripheral | Setting | Value |
|---|---|---|
| **ADC1** | IN0, IN1 | enabled (PA0, PA1) |
| | Temperature Sensor Channel | enabled |
| | Vrefint Channel | enabled |
| | Scan / Continuous mode | Disabled / Disabled |
| | Resolution | 12 bits |
| **I2C1** | Mode | I2C |
| | Pins | **PB8 → I2C1_SCL**, **PB9 → I2C1_SDA** (moved from the default PB6/PB7) |
| | GPIO Settings | PB8 and PB9: **Pull-up** (no external resistors on the bus) |
| | Speed | Standard mode, 100 kHz |
| **SPI2** | Mode | Full-Duplex Master, Hardware NSS **Disable** |
| | Pins | **PB13** SCK, **PB14** MISO, **PB15** MOSI |
| | Data size / First bit | 8 bits / MSB first |
| | Prescaler | **32** → 1.3125 Mbit/s |
| | CPOL / CPHA | Low / 1 Edge (SPI mode 0) |
| **PB12** | GPIO_Output, label **SPI2_CS**, initial level **High** | the driver uses the generated `SPI2_CS_Pin` macro |
| **PA4** | GPIO_Input, **Pull-up**, label **TS_BIAS** | bias current for the transistor sensor on PA0 |
| **TIM6** | Activated | yes |
| | Prescaler / Counter Period | **8399** / **999** → 10 Hz |
| | NVIC | **TIM6 global interrupt, DAC1 and DAC2 underrun error** enabled |
| **USART2** | 115200 8N1 (preset) | NVIC: **USART2 global interrupt** enabled |
| **GPIO → NVIC** | EXTI line[15:10] interrupts | enabled (button B1) |
| **SYS** | Timebase Source | **SysTick** |
| **NVIC → Code generation** | Hard fault interrupt | "Generate IRQ handler" **off**: `HardFault_Handler` lives in `app/diag.c` (post-mortem dump); with the generated one the link fails on a duplicate symbol. |

Nothing else needs configuring for the diagnostics: the watchdog (IWDG),
the DWT cycle counter and the 4 KB backup SRAM are set up by `diag_init()`
directly through CMSIS registers.

## Project Manager tab
* Code Generator: one `.c/.h` pair per peripheral.

## Hooking the application into the generated code
All application code is in `Core/Inc/app/` and `Core/Src/app/`. The only
change to the generated `Core/Src/main.c` is inside the `USER CODE` blocks,
so regenerating from the `.ioc` never touches it:

```c
/* USER CODE BEGIN Includes */
#include "app/app.h"
/* USER CODE END Includes */
...
  /* USER CODE BEGIN 2 */
  app_init();
  /* USER CODE END 2 */

  while (1)
  {
    /* USER CODE END WHILE */
    /* USER CODE BEGIN 3 */
    app_loop();
  }
  /* USER CODE END 3 */
```

The console is on the ST-LINK virtual COM port at 115200 baud
(`screen /dev/tty.usbmodem* 115200` on macOS).

# STM32 Embedded Sensor Gateway

[![firmware-build](https://github.com/vinjamurisaideepika/stm32-sensor-gateway/actions/workflows/build.yml/badge.svg)](https://github.com/vinjamurisaideepika/stm32-sensor-gateway/actions/workflows/build.yml)
![MCU](https://img.shields.io/badge/MCU-STM32F446RE%20(Cortex--M4)-03234B)
![Language](https://img.shields.io/badge/C11-bare--metal%20%2B%20HAL-blue)
![Tests](https://img.shields.io/badge/host%20tests-ASan%20%2B%20UBSan-brightgreen)

Firmware for a **NUCLEO-F446RE** that collects data from an **ADC, an I²C sensor
and an SPI sensor**, checks every reading, tracks the health of each sensor and
forwards the data over **UART** to a PC, where a small Python bridge writes
**CSV** or publishes to **MQTT**. The two digital sensors are emulated by an
**ESP32-S3**, so the whole setup can be built on a breadboard for a few euros.

The focus of this project is **making failures visible and debuggable**: a
HardFault post-mortem that survives the reset, watchdog and reset-cause
reporting, I²C bus recovery, per-bus error counters, DWT timing, and a
`fault` command that reproduces each bug on purpose so it can be studied with
a logic analyser and GDB.

> **Kurzfassung (Deutsch):** STM32-basierter Sensor-Gateway (NUCLEO-F446RE,
> HAL, C11) mit ADC, I²C und SPI, interruptgesteuertem Scheduler (TIM6, EXTI,
> UART-RX-Ringpuffer) und modularer Treiberarchitektur. Schwerpunkt
> Fehlersuche: HardFault-Analyse über Backup-SRAM, Watchdog mit
> Reset-Ursache, I²C-Bus-Recovery, Fehlerzähler pro Bus und reproduzierbare
> Debugging-Labs mit Logic Analyzer und GDB. Hardwareunabhängige Module sind
> mit 49 Unit-Tests (AddressSanitizer/UBSan) auf dem PC abgedeckt; CI baut die
> Firmware mit `arm-none-eabi-gcc -Werror` und führt cppcheck aus.

---

## Contents
- [Features](#features)
- [Hardware](#hardware)
- [Firmware architecture](#firmware-architecture)
- [Build, flash, test](#build-flash-test)
- [Serial console](#serial-console)
- [Debugging toolkit](#debugging-toolkit)
- [Debugging case studies](#debugging-case-studies)
- [Testing strategy](#testing-strategy)
- [Measurements](#measurements)
- [Repository layout](#repository-layout)
- [Roadmap](#roadmap)

## Features

| Area | What is implemented |
|---|---|
| **ADC** | Internal temperature sensor, VREFINT (real VDDA), a 1N4148 diode as thermometer (PA0), voltage divider (PA1). 8× oversampling, VDDA compensation, factory calibration values from system memory. |
| **I²C** | Register-based sensor at 0x48 (`HAL_I2C_Mem_Read`, repeated START), WHO_AM_I check, range validation, **bus recovery** (9 SCL clocks + STOP) when the bus locks up, bus scan. |
| **SPI** | 9-byte frames at 1.31 MHz, software chip select, header + XOR checksum, sequence-gap detection, raw-frame dump, run-time **SPI mode switch** for experiments. |
| **Timers / interrupts** | TIM6 10 Hz scheduler tick, EXTI button (B1) with debounce, interrupt-driven UART RX into a lock-free SPSC ring buffer. ISRs only set flags or copy one byte. |
| **Reliability** | Sensor health state machine with hysteresis (3 failures → OFFLINE) and retry back-off; status LED (1 Hz healthy / 5 Hz degraded); IWDG watchdog. |
| **Diagnostics** | Reset cause from `RCC_CSR`, boot counter and **HardFault record in backup SRAM**, CFSR/HFSR decoding, DWT cycle-counter timing, error counters for every bus. |
| **Output** | Human-readable text, CSV, or **JSON lines**; formatting without floats or `printf` (fixed-point). |
| **Host side** | `tools/host/gateway_bridge.py`: serial → CSV / MQTT, detects lost SPI frames and MCU reboots. |
| **Quality** | 49 host unit tests under ASan + UBSan, coverage report, cppcheck, `-Wall -Wextra -Werror` cross-build in GitHub Actions. |

## Hardware

```mermaid
flowchart LR
    subgraph NUCLEO["NUCLEO-F446RE (STM32F446RE, 84 MHz)"]
        ADC["ADC1<br/>TEMP, VREFINT, PA0, PA1"]
        I2C["I2C1<br/>PB8 SCL / PB9 SDA"]
        SPI["SPI2 + PB12 CS<br/>PB13/14/15"]
        UART["USART2<br/>ST-LINK VCP"]
        B1["B1 button (EXTI)"]
        LED["LD2 status LED"]
    end
    DIODE["1N4148 diode<br/>+ 10k"] --> ADC
    DIV["10k/10k divider"] --> ADC
    subgraph ESP["ESP32-S3 (sensor emulator)"]
        I2CS["I2C slave 0x48<br/>temp + humidity"]
        SPIS["SPI slave<br/>accelerometer"]
    end
    I2C <--> I2CS
    SPI <--> SPIS
    UART <-->|USB| PC["PC: terminal or<br/>gateway_bridge.py"]
    PC -->|MQTT| BROKER["MQTT broker"]
    LA["8-ch logic analyser<br/>PulseView"] -.-> I2C
    LA -.-> SPI
```

- Pin map, breadboard circuits and analyser hookup: [docs/wiring.md](docs/wiring.md)
- CubeMX settings to recreate the IDE project: [docs/cubemx-config.md](docs/cubemx-config.md)
- ESP32-S3 emulator sketch: [firmware/esp32s3_sensor_emulator](firmware/esp32s3_sensor_emulator/esp32s3_sensor_emulator.ino)

Why emulate the sensors? It makes the "sensor" side fully controllable: the
register map and frame format are known, and the emulator can be changed to
misbehave on purpose. The STM32 drivers use the same HAL calls a real
TMP117 / LIS3DH-style part would need.

## Firmware architecture

```
+--------------------------------------------------------------------+
| Application   app.c       scheduler, console commands, LED          |
|               telemetry   text / CSV / JSON line formatting    [P]  |
|               sensor_health  ONLINE/OFFLINE state machine      [P]  |
+--------------------------------------------------------------------+
| Drivers       drv_adc_sensors   drv_vsensor_i2c   drv_vsensor_spi   |
|               adc_math  vsensor_codec  (conversions, validation)[P] |
| Comms         uart_console (IRQ RX -> ring_buffer [P], printf)      |
| Diagnostics   diag (reset cause, HardFault, IWDG, DWT, injection)   |
|               fault_decode (CFSR/HFSR/RCC_CSR -> text)         [P]  |
+--------------------------------------------------------------------+
| STM32 HAL + CubeMX-generated init (main.c, msp, it)                 |
+--------------------------------------------------------------------+
[P] = pure C, no HAL: compiled into the firmware AND the host unit tests
```

Design rules (also in [CLAUDE.md](CLAUDE.md)):
- **ISRs do almost nothing.** TIM6 increments a tick counter, EXTI sets a
  flag, UART RX pushes one byte into the ring buffer. All work happens in
  `app_loop()`, so timing problems show up in one place and can be measured.
- **Hardware access is separated from logic.** Every byte-order, checksum,
  calibration or formatting rule lives in a pure module and is unit-tested on
  the PC. The drivers only move bytes.
- **No dynamic memory, no floats in printf.** Values are fixed-point
  (mV, centi-°C).
- **Never trust the bus.** Every reading is validated (header, checksum,
  physical range) before it is used; a failure is counted by type.

Main loop:

```mermaid
sequenceDiagram
    participant TIM6 as TIM6 ISR (10 Hz)
    participant RX as USART2 RX ISR
    participant Loop as app_loop()
    TIM6->>Loop: s_ticks++
    RX->>Loop: byte -> ring buffer
    loop forever
        Loop->>Loop: kick IWDG
        Loop->>Loop: assemble command line, execute
        Loop->>Loop: UART RX still armed? (self-check)
        Loop->>Loop: every N ticks: sample ADC, I2C, SPI -> health -> output
    end
```

## Build, flash, test

**STM32CubeIDE (day-to-day):** generate the project as described in
[docs/cubemx-config.md](docs/cubemx-config.md), call `app_init()` /
`app_loop()` from `main.c`, build and run.

**Command line (same build as CI):**
```bash
sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi
cd tools/ci
# fetch HAL + CMSIS once (see .github/workflows/build.yml), then:
make -j
# flash with STM32CubeProgrammer or OpenOCD:
openocd -f board/st_nucleo_f4.cfg -c "program build/firmware.elf verify reset exit"
```

**Host unit tests (no board needed):**
```bash
make -C tests            # 49 tests, AddressSanitizer + UBSan
make -C tests coverage   # line coverage per module
```

**Host bridge:**
```bash
pip install -r tools/host/requirements.txt
python tools/host/gateway_bridge.py --port /dev/ttyACM0 --csv log.csv
python tools/host/gateway_bridge.py --port COM5 --mqtt localhost --topic lab/gateway
python -m pytest tools/host -q
```

## Serial console

115200 8N1 on the ST-LINK virtual COM port. Commands:

| Command | Purpose |
|---|---|
| `status` | sensor health (ONLINE/OFFLINE, ok/error counts), settings |
| `diag` | reset cause, boot count, stored HardFault, loop timing, I²C / SPI / UART error counters |
| `read`, `rate <ms>`, `stream on\|off` | sampling control |
| `format text\|csv\|json` | output format (B1 cycles it) |
| `cal <°C>` | calibrate the diode thermometer to a reference temperature |
| `scan`, `i2creset` | I²C address scan, manual bus recovery |
| `spi`, `spi mode <0-3>` | last raw SPI frame in hex, change SPI mode |
| `fault <name>` | inject a fault: `busread`, `buswrite`, `div0`, `undef`, `hang`, `uart` |
| `clearfault`, `reboot` | forget the stored fault, software reset |

Output formats (layout example; the values are illustrative, not a capture):
```
[12000 ms] ADC vdda=3301mV mcu=31.25C diode=612/25.00C div=1650mV | I2C T=23.10C RH=45.20% #17 | SPI a=(12,-980,150)mg #42
{"t_ms":12000,"vdda_mv":3301,"mcu_c":31.25,"diode_mv":612,"diode_c":25.00,"div_mv":1650,"i2c_t_c":23.10,"i2c_rh":45.20,"i2c_cnt":17,"spi_seq":42,"ax_mg":12,"ay_mg":-980,"az_mg":150}
```

> 📷 **TODO:** replace with a real terminal screenshot → `docs/images/console.png`

## Debugging toolkit

What is built into the firmware, and why:

| Tool | Where | What it answers |
|---|---|---|
| Reset cause + boot counter | `diag_init()` reads and clears `RCC_CSR` | "Did it reboot? Watchdog, brown-out, or a crash?" |
| HardFault post-mortem | naked `HardFault_Handler` → stacked R0-R3, R12, LR, PC, xPSR + CFSR/HFSR/BFAR/MMFAR into **backup SRAM**, then reset; printed at next boot | "Which instruction crashed, and why?" without a debugger attached. If a debugger *is* attached it stops on a `BKPT` instead. |
| Fault decoding | `fault_decode.c` | `CFSR=0x00008200` → `PRECISERR BFARVALID`, plus a hint when the PC is unreliable (imprecise bus fault) |
| Watchdog | IWDG, ~4 s, frozen while the core is halted (`DBGMCU_APB1_FZ_DBG_IWDG_STOP`) | A stuck loop recovers by itself, breakpoints don't cause resets |
| Divide-by-zero trap | `SCB->CCR.DIV_0_TRP` | Integer division by zero faults instead of silently returning 0 |
| DWT cycle counter | `diag_cycles()` around sampling and output | Microsecond timing of each part of the loop |
| Bus error counters | `diag` command | I²C: NACK/timeout/BUSY/range/recoveries. SPI: header/checksum/range/missed frames. UART: overruns, dropped bytes, re-arms |
| Raw data | `spi`, `scan` | See the bytes before any interpretation |
| Fault injection | `fault <name>`, `spi mode <n>` | Reproduce each failure on demand |
| Lab instruments | USB logic analyser + PulseView, ST-LINK + GDB/OpenOCD, multimeter | Wire-level truth |

## Debugging case studies

Each case below is a failure that is typical for this kind of system. For
each one the firmware contains the fix **and** a way to bring the bug back,
so it can be observed with real instruments. Step-by-step instructions and
the GDB / PulseView commands are in **[docs/debugging-labs.md](docs/debugging-labs.md)**.

> ✍️ **Evidence placeholders:** the "Observed" lines and screenshots must come
> from my own board. Anything marked **TODO** has not been measured yet.

### 1. HardFault: finding the crashing line after the fact
- **Symptom:** board reboots, nothing useful on the console.
- **How it is found:** the HardFault handler copies the exception stack frame
  and fault registers into backup SRAM (not cleared by a reset). The next
  boot prints e.g. `CFSR -> FORCED PRECISERR BFARVALID`, `BFAR=0x20100000`,
  and the PC. `arm-none-eabi-addr2line -e firmware.elf <PC>` gives file and
  line. With GDB attached: `break diag_hardfault_c`, `list *frame[6]`.
- **The trap:** `fault buswrite` produces an **IMPRECISE** bus fault: the
  write sat in the write buffer and failed after the CPU had moved on, so the
  stacked PC points *after* the guilty store and BFAR is invalid. The decoder
  flags this; setting `ACTLR.DISDEFWBUF` makes it precise while debugging.
- **Code:** [`diag.c`](firmware/stm32/Core/Src/app/diag.c), [`fault_decode.c`](firmware/stm32/Core/Src/app/fault_decode.c)
- **Observed:** _TODO - boot log for `busread` and `buswrite`, addr2line output_

### 2. I²C bus stuck after the MCU resets mid-transfer
- **Symptom:** after pressing RESET, the I²C sensor sometimes never comes
  back; `HAL_I2C_Mem_Read` returns `HAL_BUSY` forever. Power-cycling both
  boards fixes it.
- **How it is found:** `diag` shows `busy` rising. Logic analyser on
  SDA/SCL: SCL idles high, **SDA is held low by the slave**. The reset hit in
  the middle of a byte the slave was sending; it is waiting for clocks.
- **Root cause:** an I²C slave has no reset line; only the master was reset.
  The STM32 I2C peripheral sees SDA low and reports the bus as BUSY.
- **Fix:** `vsensor_i2c_bus_recover()`: switch PB8/PB9 to open-drain GPIO,
  clock SCL up to 9 times until SDA is released, generate a STOP, software-
  reset the peripheral, hand the pins back. Runs at boot if SDA is low, and
  whenever a read returns BUSY or a bus error.
- **Code:** [`drv_vsensor_i2c.c`](firmware/stm32/Core/Src/app/drv_vsensor_i2c.c)
- **Observed:** _TODO - PulseView capture of SDA stuck low and of the 9 recovery clocks_

### 3. SPI data is garbage: clock mode mismatch
- **Symptom:** accelerometer values jump randomly or the sensor goes OFFLINE.
- **How it is found:** `diag` → only `header` errors, no HAL errors (the
  transfer itself "works"). `spi` dumps the raw frame: the first byte is not
  `0xA5` but a bit-shifted version of it. PulseView decodes the capture
  correctly only in mode 0.
- **Root cause:** master and slave sample on different clock edges
  (CPOL/CPHA). Reproduce with `spi mode 1`.
- **Fix / defence:** both sides in mode 0, and the frame carries a fixed
  header + XOR checksum so a wrong mode is *detected* instead of producing
  plausible-looking wrong numbers. The header check runs first because a
  shifted header is the clearest signature of this exact bug.
- **Related:** CS-to-first-clock delay (`VSENSOR_SPI_CS_SETUP_US`), because
  the ESP32 SPI slave needs time to arm after CS falls.
- **Code:** [`vsensor_codec.c`](firmware/stm32/Core/Src/app/vsensor_codec.c), [`drv_vsensor_spi.c`](firmware/stm32/Core/Src/app/drv_vsensor_spi.c)
- **Observed:** _TODO - raw frame in mode 1, CS→SCK delay measured with the analyser_

### 4. Console stops responding after a breakpoint (UART overrun)
- **Symptom:** after halting at a breakpoint and typing in the terminal, the
  console never echoes again. Streaming output still works.
- **How it is found:** `HAL_UART_ErrorCallback` fires with
  `ErrorCode = 0x08` (ORE). In the HAL source: on an overrun the driver ends
  the interrupt reception (`UART_EndRxTransfer`), so no more RX interrupts.
- **Root cause:** reception is never re-armed after an error.
- **Fix:** re-arm in the error callback, count errors, plus a main-loop
  self-check that revives RX if it is ever found stopped. Reproduce with
  `fault uart` (disables the fix, blocks interrupts 1 s); B1 recovers.
- **Code:** [`uart_console.c`](firmware/stm32/Core/Src/app/uart_console.c)
- **Observed:** _TODO - `diag` uart line after the lab_

### 5. Watchdog: recovering from hangs without breaking debugging
- **Symptom A:** a hang (e.g. an endless wait on a flag) freezes the gateway
  until someone presses RESET.
- **Symptom B:** after enabling the IWDG, every breakpoint resets the board
  after a few seconds.
- **Fix:** IWDG with a 4 s timeout, kicked once per loop; the boot banner
  prints `reset cause: independent watchdog`, so a recovered hang is still
  visible. `DBGMCU_APB1_FZ_DBG_IWDG_STOP` freezes the watchdog while the core
  is halted. Reproduce with `fault hang`.
- **Code:** [`diag.c`](firmware/stm32/Core/Src/app/diag.c)
- **Observed:** _TODO - time from `fault hang` to reset (LSI is only ±50 % accurate)_

### 6. Internal temperature sensor reads tens of degrees wrong
- **Symptom:** `mcu=` far from plausible values.
- **Root cause:** sampling time. The datasheet requires ≥ 10 µs for the
  temperature sensor; with the CubeMX default of 3 cycles the ADC sample
  capacitor does not settle. Second error source: VDDA is not exactly 3.3 V
  on USB power, but the factory calibration was done at 3.3 V.
- **Fix:** 480-cycle sampling for internal channels, VDDA measured via
  VREFINT and used to rescale. The maths is covered by host tests
  (`test_mcu_temp_compensates_vdda`).
- **Code:** [`drv_adc_sensors.c`](firmware/stm32/Core/Src/app/drv_adc_sensors.c), [`adc_math.c`](firmware/stm32/Core/Src/app/adc_math.c)
- **Observed:** _TODO - reading with 3 vs 480 cycles_

### Bugs caught by unit tests before reaching the board
- Small negative fixed-point values losing their sign (`-5` centi-°C printed
  as `0.05`) → `test_format_small_negative_keeps_sign`
- CSV rows with a different column count when a sensor is offline →
  `test_csv_column_count_stable`
- SPI sequence counter wrap 255 → 0 counted as lost frames → `test_seq_missed`
- A single bit flip anywhere in an SPI frame must be caught →
  `test_spi_single_bit_flip_detected`

## Testing strategy

| Level | What | Where |
|---|---|---|
| Unit (host) | 7 pure modules, 49 tests, ASan + UBSan, `-Wconversion -Werror` | [`tests/`](tests) |
| Contract | The exact JSON line from the C test is parsed by the Python tests | [`tools/host/tests`](tools/host/tests) |
| Static analysis | cppcheck (warning, style, performance, portability) | CI |
| Build | Cross-compile with `-Wall -Wextra -Werror`, memory usage printed | CI |
| On target | Debugging labs with logic analyser and GDB | [docs/debugging-labs.md](docs/debugging-labs.md) |

## Measurements

To be filled in from my own hardware (nothing here is estimated):

| Quantity | Value | How |
|---|---|---|
| Flash / RAM usage | see the CI log (`arm-none-eabi-size`) | build output |
| `sample_all()` duration | _TODO µs_ | `diag` (DWT) |
| Text / JSON line output time | _TODO µs_ | `diag` (DWT) |
| I²C read transaction (5 bytes @ 100 kHz) | _TODO µs_ | PulseView |
| SPI frame (9 bytes @ 1.31 MHz) incl. CS setup | _TODO µs_ | PulseView |
| Diode temperature coefficient | _TODO mV/°C_ | finger / hair dryer + reference thermometer |
| VDDA on USB power | _TODO mV_ | `vdda=` vs multimeter |

## Repository layout

```
firmware/
  stm32/Core/{Inc,Src}/app/   our firmware (drivers, app, diagnostics)
  esp32s3_sensor_emulator/    Arduino sketch: I2C slave 0x48 + SPI slave
tests/                        host unit tests (make -C tests)
tools/
  ci/                         command-line build used by GitHub Actions
  host/                       gateway_bridge.py (serial -> CSV / MQTT) + tests
docs/
  wiring.md                   pins, breadboard circuits, analyser hookup
  cubemx-config.md            CubeMX settings
  debugging-labs.md           step-by-step reproduction of every case study
  images/                     captures and screenshots
```

## Roadmap
- UART TX via DMA with a TX ring buffer (Lab 7 shows why: blocking `printf`
  costs milliseconds per line)
- ADC scan mode with DMA instead of polling 4 channels
- FreeRTOS port: sensor tasks + queue to a UART task, stack watermark checks
- Low-power: sleep between TIM6 ticks, measure current with the Nucleo IDD jumper
- Replace one emulated sensor with a real part (e.g. BME280 on I²C)

## Skills shown

Embedded C (C11) · STM32 HAL / CMSIS · Cortex-M4 fault handling · ADC, I²C,
SPI, UART, GPIO/EXTI, timers, IWDG · interrupt-driven design · state machines ·
driver layering · logic analyser / GDB / OpenOCD debugging · host-based unit
testing with sanitizers · static analysis · GitHub Actions CI · Python tooling
(pyserial, MQTT).

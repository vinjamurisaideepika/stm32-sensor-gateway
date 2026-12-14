# STM32 Embedded Sensor Gateway

[![firmware-build](https://github.com/vinjamurisaideepika/stm32-sensor-gateway/actions/workflows/build.yml/badge.svg)](https://github.com/vinjamurisaideepika/stm32-sensor-gateway/actions/workflows/build.yml)
![MCU](https://img.shields.io/badge/MCU-STM32F446RE%20(Cortex--M4)-03234B)
![Language](https://img.shields.io/badge/C11-bare--metal%20%2B%20HAL-blue)
![Tests](https://img.shields.io/badge/host%20tests-ASan%20%2B%20UBSan-brightgreen)

I wrote this firmware for a **NUCLEO-F446RE**. It measures temperature with a
**2N2222 transistor used as a sensor** and with the chip's internal sensor,
checks every reading, tracks the health of each sensor and forwards the data
over **UART** to a PC, where my Python bridge writes **CSV** or publishes to
**MQTT**. The firmware also has drivers for an **I²C and an SPI sensor**
with a protocol I defined; I test those in a host simulation and, on the
board, through their failure path with no device answering.
The whole bench is a Nucleo, one 2N2222, a breadboard and jumper wires:
no resistors and no sensor modules.

My focus was **making failures visible and debuggable**: a HardFault
post-mortem that survives the reset, watchdog and reset-cause reporting, I²C
bus recovery, per-bus error counters, DWT timing, and a `fault` command that
reproduces each bug on purpose so I can study it on the board.
Everything in the board results below I measured on my NUCLEO-F446RE.

> **Scope and limitations**
> - **No I²C or SPI device is connected.** Those drivers, the SPI mode
>   mismatch case and the I²C bus recovery sequence are tested in the host
>   simulation; on the board only the "no device answers" error path ran.
> - **Board vs. simulation:** every result below is labelled **Board**,
>   **QEMU**, **Simulation** or **Calculated**.
> - **The 2N2222 is not calibrated.** Its bias comes from the PA4 internal
>   pull-up (30–50 kΩ per the datasheet, varies from chip to chip and with
>   temperature), and I have no reference thermometer. The readings show
>   temperature *changes*, not absolute °C.
> - **UART output is blocking:** one 95-character line holds the main loop
>   for 8.47 ms (measured with DWT). TX via DMA is the obvious next
>   optimisation.
> - **No RTOS:** the firmware is a super-loop with a timer tick and
>   interrupt-driven RX. A FreeRTOS port is a planned extension.
> - **MQTT output** is implemented in the bridge but I have not used it with
>   a broker on my bench.

![Board recording: 2N2222 thermometer warmed by my fingers](docs/images/board-diode-warming.png)

*Recorded on my NUCLEO-F446RE with `gateway_bridge.py --csv`
([raw data](docs/evidence/diode-warming-2026-12-14.csv), plot:
`tools/host/plot_diode.py`). I held the transistor between my fingers and
let go: its voltage fell from about 545 mV to about 535 mV and came back,
while the chip's own sensor stayed at 30.0–30.7 °C, so the dip is the
transistor warming, not the board. With the typical −2 mV/°C that is about
5 °C. I have no reference thermometer, so the absolute °C value is not
calibrated; only the change is meaningful.*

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

## Features

| Area | What is implemented |
|---|---|
| **ADC** | Internal temperature sensor, VREFINT (real VDDA), a diode-connected NPN transistor as thermometer (measured on A0 = PA0, biased by the internal pull-up of A2 = PA4), auxiliary ADC self-test input (PA1). 8× oversampling, VDDA compensation, factory calibration values from system memory. |
| **I²C** | Register-based sensor at 0x48 (`HAL_I2C_Mem_Read`, repeated START), WHO_AM_I check, range validation, **bus recovery** (9 SCL clocks + STOP) when the bus locks up, bus scan. Tested in simulation. |
| **SPI** | 9-byte frames at 1.31 MHz, software chip select, header + XOR checksum, sequence-gap detection, raw-frame dump, run-time **SPI mode switch** for experiments. Tested in simulation. |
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
    TR["2N2222 as temperature sensor<br/>(bias: PA4 internal pull-up)"] --> ADC
    AUX["PA1 jumper<br/>GND / 3V3 self-test"] --> ADC
    UART <-->|USB| PC["PC: terminal or<br/>gateway_bridge.py"]
    PC -->|MQTT| BROKER["MQTT broker"]
```

| My bench | The board running |
|---|---|
| ![NUCLEO-F446RE and the 2N2222 on a breadboard](docs/images/bench/bench-overview.jpg) | ![NUCLEO-F446RE close-up with its LEDs on](docs/images/bench/bench-board-closeup.jpg) |

How the transistor is wired (diode-connected NPN, no resistor):

```
 A2 = PA4  (GPIO input, internal pull-up 30-50 kOhm to 3V3)  -> bias current
   |
   +------- A0 = PA0  (ADC input)                             -> measurement
   |
 C + B   (collector and base joined by the red wire)
  2N2222
   E
   |
  GND
```

PA4 only supplies the bias current through its pull-up; PA0 measures the
base-emitter voltage (about 545 mV on my board). Both are on the same node.

- Parts list, pin map, more bench photos, breadboard circuits and analyser hookup: [docs/wiring.md](docs/wiring.md)
- No resistors needed: the transistor sensor is biased by the internal
  pull-up of PA4, and the I²C lines use the STM32's internal pull-ups.
- CubeMX settings to recreate the IDE project: [docs/cubemx-config.md](docs/cubemx-config.md)

For the digital sensors I defined the register map and frame format myself,
so the host simulation can feed the firmware's own codec and inject faults
on purpose. The STM32 drivers use the same HAL calls a real TMP117 /
LIS3DH-style part would need.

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

Design rules:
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

**Command line (same build as CI):**
```bash
# toolchain: brew install --cask gcc-arm-embedded   (macOS)
#            sudo apt install gcc-arm-none-eabi libnewlib-arm-none-eabi openocd   (Linux)
make -C tools/ci deps     # STM32F4 HAL + CMSIS into tools/ci/vendor (once)
make -C tools/ci -j       # build/firmware.elf + firmware.bin
make -C tools/ci flash    # program the Nucleo over the on-board ST-LINK
```

**STM32CubeIDE (for the debugger views):** the `.ioc` settings are in
[docs/cubemx-config.md](docs/cubemx-config.md); `main.c` only calls
`app_init()` / `app_loop()`.

**All checks in one go:** `./check.sh` (unit tests, coverage, host bridge
tests, and the cross-build when the ARM toolchain is installed).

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
| `cal <°C>` | calibrate the transistor thermometer to a reference temperature |
| `scan`, `i2creset` | I²C address scan, manual bus recovery |
| `spi`, `spi mode <0-3>` | last raw SPI frame in hex, change SPI mode |
| `fault <name>` | inject a fault: `busread`, `buswrite`, `div0`, `undef`, `hang`, `uart` |
| `clearfault`, `reboot` | forget the stored fault, software reset |

Text output on my board, with the 2N2222 on A0 and no I²C/SPI device attached:
```
[18081 ms] ADC vdda=3321mV mcu=27.07C diode=545/24.00C aux=845mV | I2C offline | SPI offline
```

Output of the host simulation (`tools/sim/gateway_sim`), which runs the
firmware's own codec, health and telemetry modules on the PC
([docs/evidence/json-sample.txt](docs/evidence/json-sample.txt)):
```
[info] i2c sensor ONLINE
[info] spi sensor ONLINE
{"t_ms":0,"vdda_mv":null,"mcu_c":null,"diode_mv":null,"diode_c":null,"aux_mv":null,"i2c_t_c":23.00,"i2c_rh":45.00,"i2c_cnt":1,"spi_seq":0,"ax_mg":0,"ay_mg":0,"az_mg":1000}
```
(ADC fields are `null` in the simulation because there is no analog input.)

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
| Lab instruments | USB logic analyser + PulseView, on-board ST-LINK + GDB/OpenOCD | Wire-level truth |

## Debugging case studies

Each case below is a failure that is typical for this kind of system. For
each one I put the fix **and** a way to bring the bug back into the firmware,
so it can be observed with real instruments. My lab procedures with the GDB /
PulseView commands are in **[docs/debugging-labs.md](docs/debugging-labs.md)**.

> **Evidence levels used below:** **Board** = measured on my NUCLEO-F446RE
> ([board log](docs/evidence/board-2026-12-14.txt)),
> **QEMU** = run on an emulated Cortex-M4,
> **Simulation** = firmware modules run on the PC with injected faults,
> **Calculated** = from datasheet values and the code.
> All outputs are in [docs/evidence/](docs/evidence). The QEMU and simulation
> files are regenerated by `tools/sim/run_all.sh`; the board log is a capture
> from the bench.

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
  flags this. Setting `ACTLR.DISDEFWBUF` turns the write buffer off, which
  makes such faults precise (Cortex-M4 TRM).
- **Code:** [`diag.c`](firmware/stm32/Core/Src/app/diag.c), [`fault_decode.c`](firmware/stm32/Core/Src/app/fault_decode.c)
- **QEMU result** (same naked handler + firmware decoder on an emulated
  Cortex-M4, [`tools/sim/qemu_fault`](tools/sim/qemu_fault),
  [log](docs/evidence/qemu-hardfault.txt)):
  ```
  fault busread
    CFSR=0x00008200 HFSR=0x40000000 -> FORCED PRECISERR BFARVALID
    BFAR=0x60000000
    addr2line: do_fault harness.c:41
  fault div0
    CFSR=0x02000000 HFSR=0x40000000 -> FORCED DIVBYZERO
    addr2line: do_fault harness.c:47
  fault undef
    CFSR=0x00010000 HFSR=0x40000000 -> FORCED UNDEFINSTR
  ```
  addr2line lands on the exact faulting line every time. QEMU has no write
  buffer, so `buswrite` shows up as *precise* there; the imprecise variant
  only happens on real silicon.
- **Board result** ([board log](docs/evidence/board-2026-12-14.txt)):
  ```
  fault busread
    CFSR=0x00008200 HFSR=0x40000000 -> FORCED PRECISERR BFARVALID
    PC=0x080014D4  BFAR=0x20100000
    addr2line: diag_inject diag.c:233        <- the exact read
  fault buswrite
    CFSR=0x00000400 HFSR=0x40000000 -> FORCED IMPRECISERR   (no BFAR)
    PC=0x080014DC  R0=0x00000001 R2=0x20100000 R3=0xDEADBEEF
  ```
  On the board the write fault is imprecise, as expected. The disassembly
  shows the failing `str r3, [r2]` at `0x080014FC`, followed by a branch to
  the shared function exit and `movs r0, #1` (that is why R0 = 1). The core
  executed those two instructions before the bus error arrived, so the
  stacked PC (`0x080014DC`) is three instructions past the real culprit.
  The registers still give it away: R2 holds the bad address and R3 the
  value that was being written. The LR of both faults (`0x08002727`) points
  into `HAL_Delay`, the last call before the fault, not the caller, so in a
  post-mortem I trust PC, not LR.
- **What I took from it:** the stacked PC is only trustworthy for precise
  faults, so the decoder always reports whether BFAR is valid before I look
  at the PC.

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
- **Calculated:** worst case 9 clocks × 10 µs + STOP ≈ 0.1 ms, so recovery
  fits easily in one sample period.
- **Evidence level:** design and calculation. I have no I²C device on my
  bench, so the recovery has not run against a real stuck slave.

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
  a slave that prepares its frame in software needs time to arm after CS
  falls.
- **Code:** [`vsensor_codec.c`](firmware/stm32/Core/Src/app/vsensor_codec.c), [`drv_vsensor_spi.c`](firmware/stm32/Core/Src/app/drv_vsensor_spi.c)
- **Simulation result** ([`gateway_sim`](tools/sim/gateway_sim.c), MISO
  stream shifted by one bit for 5 s, [log](docs/evidence/gateway-bridge-replay.txt)):
  all 5 corrupted frames were rejected as `bad-header` (0 checksum errors, so
  the header check catches it first), the sensor went OFFLINE after 3, came
  back on the first retry, and the host bridge counted the 5 lost frames. The
  header `0xA5` arrives as `0x4A`/`0x4B`.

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
- **Checked in the HAL source:** `HAL_UART_IRQHandler()` in
  `stm32f4xx_hal_uart.c` calls `UART_EndRxTransfer()` when `HAL_UART_ERROR_ORE`
  is set, then the error callback. That is exactly why RX stops.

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
- **Calculated:** reload 2000 at prescaler 64: 4.0 s at the nominal 32 kHz
  LSI, 2.7 s at 47 kHz and 7.5 s at 17 kHz (datasheet limits). Worst case
  for the main loop is far below 2.7 s.
- **Board result:** `fault hang` → the board restarts by itself and the
  banner reports `reset cause: independent watchdog`. Hand-timed with a phone
  stopwatch from the command to the LED blinking again: 6.4 s (one run,
  including reboot and reaction time). That is consistent with the 2.7–7.5 s
  window, but it is not a precise measurement of the timeout.

### 6. Internal temperature sensor: a textbook bug that did not reproduce
- **Expected symptom:** `mcu=` off because the sampling time is too short.
- **Background:** the datasheet requires ≥ 10 µs sampling for the
  temperature sensor; the CubeMX default is 3 cycles. Second error source:
  VDDA is not exactly 3.3 V on USB power, but the factory calibration was
  done at 3.3 V.
- **Fix:** 480-cycle sampling for internal channels, VDDA measured via
  VREFINT and used to rescale. The maths is covered by host tests
  (`test_mcu_temp_compensates_vdda`).
- **Code:** [`drv_adc_sensors.c`](firmware/stm32/Core/Src/app/drv_adc_sensors.c), [`adc_math.c`](firmware/stm32/Core/Src/app/adc_math.c)
- **Calculated:** ADC clock 84 MHz / 4 = 21 MHz. 3 cycles = 0.14 µs (far
  below 10 µs), 480 cycles = 22.9 µs (OK).
- **Board result** ([board log](docs/evidence/board-2026-12-14.txt)): on
  my chip at room temperature I measured **no difference**: 480 cycles gave
  29.7–30.3 °C, 3 cycles gave 30.3–30.7 °C. My first guess was that the
  8-sample averaging hid the error (only the first conversion starts from the
  VREFINT charge), so I repeated it with a single conversion: still
  29.7–30.3 °C. So the ≥ 10 µs rule is the condition under which ST
  guarantees the accuracy, not a point where the reading visibly breaks. I
  keep 480 cycles because it is the specified setting and costs only
  ~23 µs per conversion, and I corrected the claim in the code comment.

### 7. Host side: an empty CSV after a 3-minute recording
- **Symptom:** I recorded the 2N2222 for 3½ minutes with
  `gateway_bridge.py --csv`, and the file had 0 lines.
- **How I found it:** Ctrl+C only printed `^C` and `^M`. An earlier `screen`
  session had left the terminal in raw mode, so Ctrl+C was sent as a
  character instead of stopping the script. I closed the window, which
  killed the bridge. The rows were still in Python's file buffer and never
  reached the disk.
- **Fix:** the bridge flushes the CSV after every sample, so a killed
  process loses at most the line being written. In a fresh terminal a
  10-second test gave `samples=33 bad_lines=0`, and the full recording gave
  242 samples (the plot at the top).
- **Related bench lesson:** `[screen is terminating]` meant a second `screen`
  still held the serial port, and my typing went to the wrong window. One
  terminal per port.
- **Code:** [`gateway_bridge.py`](tools/host/gateway_bridge.py)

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
| Emulation | HardFault handler + decoder on a QEMU Cortex-M4 | [`tools/sim/qemu_fault`](tools/sim/qemu_fault) |
| Simulation | Codec, health and telemetry with injected bus faults → bridge → plot | [`tools/sim`](tools/sim) |
| On target | Fault injection, watchdog, ADC self-test and a 2N2222 recording on my NUCLEO-F446RE | [docs/debugging-labs.md](docs/debugging-labs.md), [board log](docs/evidence/board-2026-12-14.txt) |

## Measurements

| Quantity | Value | Source |
|---|---|---|
| Flash / RAM | 33,124 B (6.3 %) / 3,136 B (2.4 %) | CI build, [firmware-size.txt](docs/evidence/firmware-size.txt); 29,324 B / 3,136 B with Arm GNU Toolchain 16.2 on my Mac |
| Host unit tests | 49 / 49 pass (ASan + UBSan) | [unit-tests.txt](docs/evidence/unit-tests.txt) |
| Line coverage of pure modules | 80 – 100 % per module | [coverage.txt](docs/evidence/coverage.txt) |
| cppcheck findings | 0 | [cppcheck.txt](docs/evidence/cppcheck.txt) |
| Telemetry line length / UART time at 115200 | text 125 chars = 10.9 ms, CSV 64 = 5.6 ms, JSON 184 = 16.0 ms | host run, [line-timing.txt](docs/evidence/line-timing.txt) |
| UART output time on the board (DWT) | 8,474 µs for a 95-char line + CRLF; calculated 97 × 86.8 µs = 8.42 ms | board, `diag` |
| I²C read transaction (5 bytes @ 100 kHz) | ≈ 0.75 ms (72 clock bits + START/Sr/STOP) | calculated |
| SPI frame (9 bytes @ 1.31 MHz) + 10 µs CS setup | ≈ 65 µs | calculated |
| Transistor B-E temperature coefficient | −2 mV/°C (typical silicon value used in the code) | datasheet value; not calibrated (no reference thermometer) |
| 2N2222 voltage at room temperature | 544.9 mV mean, ±2.1 mV (1 σ) over 40 samples | board, [diode-warming-2026-12-14.csv](docs/evidence/diode-warming-2026-12-14.csv) |
| 2N2222 warmed by fingers | 544.9 → 534.6 mV (mean of 40 s at the bottom), back to 543.8 mV after about 2 min; MCU sensor 30.0–30.7 °C throughout | board, same CSV |
| `sample_all()` duration | 1,985 µs (max 2,163 µs) with no I²C/SPI device attached, so it includes the failing I²C/SPI attempts | board, `diag` (DWT) |
| VDDA on USB power | 3,321 mV | board, VREFINT |
| ADC self-test on PA1 | 3V3 → 3,320 mV (VDDA 3,321 mV), GND → 0 mV | board |
| Die temperature, 3 vs 480 sampling cycles | 30.3–30.7 °C vs 29.7–30.3 °C, no measurable difference | board |

Regenerate everything: `tools/sim/run_all.sh`.

## Repository layout

```
firmware/
  stm32/Core/{Inc,Src}/app/   application firmware (drivers, app, diagnostics)
tests/                        host unit tests (make -C tests)
tools/sim/                    QEMU fault harness, gateway simulation, run_all.sh
tools/
  ci/                         command-line build + flash (also used by GitHub Actions)
  host/                       gateway_bridge.py (serial -> CSV / MQTT) + tests
docs/
  wiring.md                   pins, breadboard circuits, analyser hookup
  cubemx-config.md            CubeMX settings
  debugging-labs.md           lab procedure for every case study
  evidence/                   generated test, QEMU and simulation outputs
  images/                     board plot and bench photos
```

## Tech stack

C11 · STM32 HAL / CMSIS · Cortex-M4 · ADC, I²C, SPI, UART, EXTI, TIM, IWDG, DWT ·
arm-none-eabi binutils (addr2line, objdump) · QEMU · Python (pyserial, paho-mqtt, pytest) ·
GitHub Actions.

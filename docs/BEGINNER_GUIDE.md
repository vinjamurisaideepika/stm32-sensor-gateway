# Beginner guide: STM32 Sensor Gateway

This guide explains the project in plain words. You do not need to know
embedded systems already. Every technical word is explained the first time
it shows up. After reading it you should be able to:

1. say in two sentences what the project does,
2. wire it up on a breadboard,
3. find your way around the folders and explain the code,
4. debug it step by step with the parts you own,
5. explain all of this in an interview.

The README and `docs/debugging-labs.md` are the detailed technical versions.
Read this first, then those.

---

## 1. The project in one minute

**What it is:** a "gateway". A gateway collects data from several sensors,
checks that the data makes sense, and sends it on to a computer.

**Plain version:** the STM32 board asks three "sensors" for a reading once a
second, checks every answer, and prints a line like this to your Mac:

```
[12000 ms] ADC vdda=3301mV mcu=31.25C diode=612/25.00C ... | I2C T=23.10C RH=45.20% #17 | SPI a=(12,-980,150)mg #42
```
(This line shows the layout only. The numbers are an example, not a real measurement.)

**The three "sensors":**

| Sensor | What it really is | How the STM32 talks to it |
|---|---|---|
| Temperature from a transistor | One NPN transistor on the breadboard. Its voltage changes a little with temperature. | **ADC** (analog-to-digital converter: turns a voltage into a number) |
| "Environment sensor" (temperature + humidity) | The ESP32 pretending to be a sensor | **I²C** (a 2-wire bus: one clock wire, one data wire) |
| "Accelerometer" (tilt in X/Y/Z) | The same ESP32 pretending to be a second sensor | **SPI** (a 4-wire bus: clock, data out, data in, and a "chip select" wire that says "I'm talking to you now") |

**Why pretend sensors?** You do not own sensor modules. The ESP32 is
programmed to answer exactly like a real sensor chip would. For the STM32
it makes no difference: it uses the same code it would use for a real chip.
A bonus: you can make the fake sensor misbehave on purpose, which is perfect
for practising debugging.

**What makes this project stand out:** it is built around *finding bugs*.
The board remembers why it crashed, counts every communication error, and
has a `fault` command that creates a bug on purpose so you can watch it.

**Two-sentence interview answer:**
> "I built an STM32 gateway that reads an analog sensor, an I²C sensor and
> an SPI sensor, validates every reading and streams it to a PC. The focus
> was debuggability: crash records that survive a reset, error counters per
> bus, I²C bus recovery, and fault injection so every failure can be
> reproduced and analysed with a logic analyser."

---

## 2. Words you will meet (the mini dictionary)

| Word | Plain meaning |
|---|---|
| **Microcontroller (MCU)** | A tiny computer on one chip. Here: STM32F446RE. |
| **Nucleo** | ST's development board. It has the STM32 chip *plus* a second chip, the **ST-LINK**, which flashes the program and gives you a USB serial port. |
| **Flashing** | Copying your compiled program into the chip's memory. |
| **Firmware** | The program running on the microcontroller. |
| **GPIO / pin** | A metal pin the chip can switch on/off or read. |
| **UART / serial console** | Simple text connection between board and Mac, like a chat window. 115200 baud = speed. |
| **HAL** | ST's library of ready-made functions (`HAL_I2C_Mem_Read`, ...). Saves you from touching registers directly. |
| **Register** | A memory address inside the chip that controls hardware. |
| **Interrupt (ISR)** | The hardware taps the CPU on the shoulder: "something happened". The CPU pauses, runs a short function, and continues. |
| **Ring buffer** | A small queue in a circle. One side writes, the other reads, no data is copied around. |
| **State machine** | Code that is always in one named "state" (e.g. ONLINE/OFFLINE) and only changes state on clear rules. |
| **HardFault** | The chip's "blue screen": the CPU did something illegal (bad address, divide by zero). |
| **Watchdog (IWDG)** | A timer that resets the chip if the program stops "petting" it. Rescues you from a frozen program. |
| **Pull-up** | A weak connection to 3.3 V that keeps a wire HIGH when nobody drives it. |
| **Logic analyser** | A USB gadget that records the HIGH/LOW pattern on up to 8 wires and shows it as a picture on the Mac. Software: **PulseView**. |
| **Unit test** | A small program on the Mac that checks one function with known inputs. No board needed. |

---

## 3. What you need (only what you own)

| Part | Used for |
|---|---|
| NUCLEO-F446RE | the gateway |
| ESP32-S3 board | the two fake sensors **and** (see section 5) the power supply for the Nucleo while the cable is on the analyser |
| 1 NPN transistor (BC547, 2N2222, 2N3904 ...) | the temperature sensor |
| 1 capacitor (~100 nF, ceramic) | smooths the transistor voltage |
| Breadboard + jumper wires | connections |
| USB logic analyser + PulseView | seeing the I²C / SPI / UART signals |
| MacBook Air M4 + USB hub | everything else |
| **one** mini-B USB cable/adapter | shared between the Nucleo and the analyser |
| the ESP32's own USB cable | stays plugged into the ESP32 the whole time |

No resistors, no diodes, no real sensors, no oscilloscope. The design was
chosen so these are not needed: the chips' **internal** pull-ups replace
resistors.

---

## 4. Wiring, step by step

> **Safety rules (read these first)**
> 1. Unplug all USB cables while you move wires.
> 2. **GND to GND** between every board and the analyser. Without a shared
>    ground the boards cannot understand each other's signals.
> 3. Never connect a 3V3 pin of one board to the 3V3 pin of the other.
> 4. Never connect 5 V to any signal pin. The signal pins are 3.3 V pins.
> 5. Before you plug anything in, check every wire once more against the table.

### 4a. Signal wires (Nucleo ↔ ESP32)

| What | Nucleo pin | Where on the Nucleo | ESP32-S3 pin |
|---|---|---|---|
| I²C clock (SCL) | PB8 | header **D15** | GPIO9 |
| I²C data (SDA) | PB9 | header **D14** | GPIO8 |
| SPI chip select (CS) | PB12 | long header **CN10 pin 16** | GPIO10 |
| SPI clock (SCK) | PB13 | **CN10 pin 30** | GPIO12 |
| SPI data ESP32 → Nucleo (MISO) | PB14 | **CN10 pin 28** | GPIO13 |
| SPI data Nucleo → ESP32 (MOSI) | PB15 | **CN10 pin 26** | GPIO11 |
| Ground | GND | any GND pin | GND |

"CN10" is the long double row of pins on the right side of the Nucleo (the
"morpho" header). The pins are numbered in pairs: odd numbers on the outer
row, even on the inner row. The small white print on the board helps.

### 4b. The transistor thermometer (Nucleo only)

```
 Nucleo A2 (PA4) ──┐
                   ├── Nucleo A0 (PA0)
                   │
   collector + base joined together (makes the transistor act like a diode)
                   │
                emitter
                   │
                  GND        capacitor from A0 to GND
```

In words:
1. Put the transistor in the breadboard.
2. Join its **collector** and **base** with a short jumper. (Pin order: BC547
   is C-B-E, 2N2222/2N3904 are E-B-C when you look at the flat side. Check
   the datasheet of yours.)
3. That joined point goes to **A0** *and* to **A2**.
4. The **emitter** goes to **GND**.
5. The capacitor goes from **A0** to **GND**.

How it works, simply: A2 is switched to "input with pull-up", so it feeds a
tiny current through the transistor. The transistor then has about 0.6 V
across it, and this voltage drops by about 2 mV for every degree it gets
warmer. A0 measures that voltage. Hold the transistor between two fingers
and you should see the `diode=` number change.

### 4c. Self-test wire (optional)

A jumper from **A1** to **GND** should read about 0 mV (`aux=`), and from
**A1** to **3V3** about the board's supply (~3300 mV). It proves that the
ADC works and is calculated correctly.

### 4d. Logic analyser wires

| Analyser channel | Connect to | Why |
|---|---|---|
| D0 | PB8 / D15 (I²C SCL) | see the I²C clock |
| D1 | PB9 / D14 (I²C SDA) | see the I²C data |
| D2 | PB12 (SPI CS) | see when an SPI frame starts and ends |
| D3 | PB13 (SPI SCK) | SPI clock |
| D4 | PB15 (SPI MOSI) | data the Nucleo sends |
| D5 | PB14 (SPI MISO) | data the ESP32 answers |
| D6 | PA2 (**CN10 pin 35**) | the Nucleo's text output (UART TX). This is the trick that lets you read the console **without** the USB cable, see section 5 |
| GND | GND | **always** |

The analyser only *listens*. It never drives the wires, so it cannot break
anything as long as GND is connected and you stay away from 5 V.

---

## 5. The one-cable problem (and how to work with it)

**The situation:** the Nucleo's ST-LINK uses a mini-B USB socket, and so
does your logic analyser. You have one mini-B cable/adapter. When it is in
the Nucleo, the analyser is unplugged, and the other way round.

**Why it matters:** the Nucleo normally gets **power**, **flashing** and the
**serial console** all through that one cable. Take the cable away and the
board switches off, so there is nothing for the analyser to see.

**The fix: let the ESP32 power the Nucleo.** The ESP32 keeps its own USB
cable plugged in all the time. Its **5V** pin carries the 5 V from that USB
cable. The Nucleo has a power input for exactly this case, called **E5V**
(external 5 V), and a jumper that chooses where power comes from.

### One-time setup

1. Unplug everything.
2. On the Nucleo, find jumper **JP5** (labelled PWR, near the top, with the
   positions **U5V** and **E5V**). Move it from **U5V** (pins 1-2) to **E5V**
   (pins 2-3). Now the Nucleo takes its power from the E5V pin instead of
   from the ST-LINK USB socket.
3. Jumper wire: **ESP32 "5V" pin → Nucleo E5V**, which is **CN7 pin 6** (the
   long header on the *left* side).
4. Jumper wire: **ESP32 GND → Nucleo GND** (for example CN7 pin 8). You
   already have this one from the signal wiring.

> ⚠ Only the 5V pin goes to E5V. Never put 5 V on a 3V3 pin or a signal pin.
> ⚠ Some cheap ESP32-S3 boards do not pass 5 V to their 5V pin until a tiny
> pad marked "IN-OUT" is soldered closed. If the Nucleo's red power LED
> stays dark in step "power up" below, that is the likely reason. Then use
> the fallback at the end of this section.
> ⚠ ST's user manual (UM1724) allows 4.75 V to 5.25 V on E5V. USB 5 V after
> the ESP32 board's protection diode is normally just under 5 V. You can't
> measure it without a multimeter, so watch for the symptoms below (board
> resets, LED flickers) and fall back if you see them.

### Daily routine

**Power up (always in this order):**
1. Plug the **ESP32** into the hub. Both boards power up. The Nucleo's red
   power LED should light.
2. Now plug the **mini-B cable into the Nucleo** (ST's manual says: external
   power first, then USB).

**Phase A: "talk and flash" (cable in the Nucleo)**
- Flash new firmware with STM32CubeIDE.
- Open the serial console (115200 baud) and type commands: `status`,
  `diag`, `spi mode 1`, `rate 100`, `fault ...`.
- Debug with breakpoints in STM32CubeIDE.

**Phase B: "look at the wires" (cable in the analyser)**
1. Unplug the mini-B cable from the Nucleo. The Nucleo **keeps running**,
   because its power now comes from the ESP32. Settings you just typed (for
   example `spi mode 1`) stay active as long as it does not reset.
2. Plug the cable into the logic analyser and open PulseView.
3. Record, decode, look (see section 7).
4. You still see what the Nucleo prints: add a **UART decoder on D6**
   (115200 baud, 8N1) and the text appears in PulseView.
5. You still see the ESP32's view: open the Arduino Serial Monitor for the
   ESP32. It prints `I2C reads=... SPI frames=...` every second.
6. Without a console you still have: the **blue B1 button** (changes the
   output format, or re-arms a dead console in Lab 4) and the **black RESET
   button** (Lab 2).

**Check you can do yourself:** I could not test on your board whether
pulling the ST-LINK cable makes the Nucleo restart. Find out: type `diag`
and note the `boot #` number, swap the cable twice, then type `diag` again.
If the number went up, the board restarted when the cable moved. Then
settings typed in Phase A are lost after the swap, and you set them up from
the ESP32 side instead (see the "without console" notes in the labs below).

**Clock note:** our CubeMX setup runs the STM32 from its internal clock
(HSI, check the "PLL Source Mux" box shows HSI in the Clock Configuration
tab). This matters here: the Nucleo can also take an 8 MHz clock from the
ST-LINK chip, and without USB that clock may be missing, which stops the
board from starting. If the Nucleo ever does not start on E5V, press the
black RESET button once.

**Going back to normal:** to power the Nucleo from its own USB again, unplug
everything, remove the E5V wire, and move JP5 back to U5V.

**Fallback if the ESP32 cannot power the Nucleo:** do everything in Phase A
(console, error counters, `spi` raw frame dump, breakpoints) and use the
ESP32's Serial Monitor as your second window. You lose the waveform
pictures but not the debugging itself. Most bugs in this project can be
proven from the counters alone.

### What the logic analyser is for in this project

| Question | What you look at |
|---|---|
| Does the I²C sensor answer at all? | An **ACK** after the address byte 0x48 in the I²C decoder. A NACK means "nobody home". |
| Is the I²C bus stuck? | SDA (D1) staying LOW while SCL (D0) is HIGH and nothing moves. |
| Did the bus recovery work? | 9 clock pulses on SCL, then SDA going HIGH (Lab 2). |
| Is SPI in the right mode? | Decode the same recording in mode 0 and mode 1: only one gives `A5` as first byte (Lab 3). |
| How long does an SPI frame take? | Time from CS going LOW to CS going HIGH. |
| What is the board printing while the cable is on the analyser? | UART decoder on D6. |

---

## 6. The folders, and what lives where

```
stm32-sensor-gateway/
├── firmware/
│   ├── stm32/Core/Inc/app/        header files (.h): the "menu" of each module
│   ├── stm32/Core/Src/app/        source files (.c): the code that runs on the STM32
│   └── esp32s3_sensor_emulator/   the ESP32 program that pretends to be the 2 sensors
├── tests/                         unit tests: run the pure-logic code on the Mac
├── tools/
│   ├── ci/                        command-line build, used by GitHub to compile on every push
│   ├── host/                      gateway_bridge.py: reads the board's output on the Mac, saves CSV / sends MQTT
│   └── sim/                       simulations: crash test in QEMU (a fake CPU), fake bus faults
├── docs/
│   ├── wiring.md                  pin tables (technical)
│   ├── cubemx-config.md           how to recreate the STM32CubeIDE project
│   ├── debugging-labs.md          the technical lab steps
│   ├── evidence/                  saved outputs of tests and simulations
│   └── BEGINNER_GUIDE.md          this file
├── .github/workflows/build.yml    the automatic check GitHub runs on every push
└── ship.sh                        runs all checks locally before committing
```

**Header vs source file:** a `.h` file lists *what* a module offers (function
names, data types). The `.c` file contains *how* it does it. Other files
only include the `.h`.

**Why are only "app" files in the repo?** STM32CubeIDE generates a lot of
code for you (start-up code, ST's HAL library, `main.c`). You generate that
yourself from `docs/cubemx-config.md`. Our own code lives in the `app`
folders and is called from `main.c` with two lines: `app_init()` once, then
`app_loop()` forever.

---

## 7. The code, file by file, in plain words

Think of the firmware as a small company:

```
 Boss (app.c)            decides what happens when, answers your commands
 Workers (drivers)       drv_adc_sensors, drv_vsensor_i2c, drv_vsensor_spi: fetch the raw bytes
 Checkers (pure logic)   vsensor_codec, adc_math, sensor_health, telemetry: check and convert
 Messenger               uart_console: text in and out over USB
 Doctor (diag)           notes why the board crashed or restarted, runs the watchdog
```

"Pure logic" modules never touch hardware. That is why they can be tested on
the Mac (folder `tests/`).

### `app.c` – the boss

- **`app_init()`** runs once at power-up: prints a welcome banner with the
  reset reason, prints the crash record if the last run crashed, sets up
  each sensor, tries one reading from each, starts the watchdog and starts
  a timer that ticks 10 times per second.
- **`app_loop()`** runs forever, very fast. Each pass it:
  1. pets the watchdog ("I'm still alive"),
  2. checks if you typed a full command line, and runs it,
  3. checks if the B1 button was pressed,
  4. checks the console still listens (self-repair, see Lab 4),
  5. if enough ticks have passed (1 s by default): reads all sensors and prints one line.
- **The interrupt functions at the bottom** (`HAL_TIM_PeriodElapsedCallback`,
  `HAL_GPIO_EXTI_Callback`, ...) do almost nothing: add 1 to a counter or
  set a flag. The real work happens in `app_loop()`.

  *Why?* Interrupts pause everything else. Short interrupts keep timing
  predictable, and all work happens in one place where you can measure it.
  This is a classic interview question.
- **`handle_command()`** compares the typed word (`status`, `diag`, `spi`
  ...) and calls the matching function. It is a list of `if / else if`.

### `drv_vsensor_i2c.c` – the I²C worker

- **`vsensor_i2c_read()`** calls `HAL_I2C_Mem_Read()`. On the wire that is:
  "START, address 0x48 + write, register number, START again, address 0x48 +
  read, 5 data bytes, STOP". You can see each of those pieces in PulseView.
- If the read fails, it **counts the type of failure** (busy, timeout,
  other). Counting by type is what makes `diag` useful.
- **`vsensor_i2c_bus_recover()`** fixes a stuck bus. Picture this: the ESP32
  is in the middle of sending a byte and holds the data wire LOW. You press
  RESET on the Nucleo. The ESP32 was not reset, so it still waits for clock
  pulses to finish its byte and keeps SDA LOW forever. The fix: the Nucleo
  takes the pins over by hand, sends up to 9 clock pulses until the ESP32
  lets go, then sends a STOP. It runs automatically at start-up and after
  certain errors.

### `drv_vsensor_spi.c` – the SPI worker

- **`vsensor_spi_read()`** pulls CS low ("ESP32, listen"), waits 10 µs so the
  ESP32 is ready, exchanges 9 bytes, pulls CS high again.
- It **never trusts** the bytes: they go to `vsc_decode_spi()` first. Only
  if that says OK are the values used. Otherwise the error type is counted.
- **`vsensor_spi_set_mode()`** changes the SPI "mode" (which clock edge the
  data is read on). Used to create a bug on purpose (Lab 3).

### `vsensor_codec.c` – the checker for sensor bytes (pure logic)

The SPI frame is 9 bytes:
```
A5 | seq | X high | X low | Y high | Y low | Z high | Z low | checksum
```
- `A5` is a fixed "header". If byte 0 is not `A5`, the data is shifted or
  garbage.
- `seq` counts up by one each frame. A jump means frames were lost.
- `checksum` is all bytes XOR-ed together. If one bit flips anywhere, the
  checksum no longer matches.
- Then a **range check**: an accelerometer value of 50,000 mg is impossible,
  so it is rejected.

The same idea for I²C: a humidity of 655.35 % means the data wire was
floating (reads all ones), so it is rejected.

### `sensor_health.c` – ONLINE / OFFLINE (pure logic, a state machine)

- A sensor starts OFFLINE and becomes ONLINE after the first good reading.
- After **3 failures in a row** it goes OFFLINE (one glitch is tolerated).
- While OFFLINE the code only retries **every 2 seconds** instead of
  hammering a broken sensor.
- The green LED shows the result: slow blink = all healthy, fast blink = a
  sensor is offline.

### `drv_adc_sensors.c` + `adc_math.c` – the analog side

- Reads 4 channels: the chip's internal temperature sensor, the internal
  1.21 V reference, the transistor (A0) and the aux input (A1).
- **Why the internal reference?** The ADC compares against the supply
  voltage, which on USB is not exactly 3.3 V. Measuring a known 1.21 V tells
  the code the real supply, and every reading is corrected with it.
- `adc_math.c` does the arithmetic in whole numbers (millivolts,
  hundredths of a degree), no floating point.
- `cal 22.5` tells the code "the transistor is at 22.5 °C right now", which
  sets the starting point of the transistor thermometer.

### `telemetry.c` + `fixed_point.c` – making the output line

- Builds the output line as text, CSV or JSON, without `printf` and without
  decimals in memory: 2310 hundredths of a degree is printed as `23.10`.
- It never writes past the end of its buffer (tested).

### `uart_console.c` + `ring_buffer.c` – the messenger

- Every received character triggers an interrupt that drops it into the
  **ring buffer**. The main loop takes characters out and builds a line.
- If the UART reports an error (e.g. a character arrived before the last one
  was collected, called "overrun"), ST's HAL library **stops listening**.
  This file restarts listening and counts the error. Without this, the
  console goes silent forever (Lab 4).
- `_write()` makes `printf` send its text over the UART.

### `diag.c` + `fault_decode.c` – the doctor

- **Reset reason:** at start-up it reads which event restarted the chip
  (power on, RESET button, watchdog, software reset) and prints it.
- **Crash record:** when a HardFault happens, the handler saves the
  CPU registers (including the address of the crashing instruction, the
  "PC") into a small memory area that survives a reset (backup SRAM). After
  the restart the board prints it. You then type
  `arm-none-eabi-addr2line -e firmware.elf <PC>` and get the file and line
  number of the crash, without a debugger.
- `fault_decode.c` turns the fault register numbers into words, e.g.
  `0x02000000` → `DIVBYZERO`.
- **Watchdog:** resets the chip if `app_loop()` stops for about 4 seconds.
  It is paused while you sit at a breakpoint, so debugging does not trigger it.
- **`diag_inject()`**: the `fault` command. Creates each bug on purpose.

### `esp32s3_sensor_emulator.ino` – the fake sensors

- `onI2cReceive()`: the Nucleo tells it which register it wants.
- `onI2cRequest()`: it sends the bytes from that register onwards.
- `buildSpiFrame()`: prepares the next 9-byte SPI answer **before** the
  Nucleo asks, because an SPI slave has no time to think while the clock runs.
- `loop()`: updates the fake values (slow sine waves) and prints a status
  line every second on the ESP32's own USB.

### `tools/host/gateway_bridge.py` – the Mac side

Reads the lines from the serial port, saves them as CSV or sends them to an
MQTT broker (a message server), and warns if SPI frames went missing or the
board restarted.

---

## 8. Debugging, step by step

Always go from simple to complex. Most problems are found in step 1 or 2.

### Step 0: is it alive?
| Check | Good | If not |
|---|---|---|
| Nucleo red power LED | on | power: USB cable, or JP5/E5V wiring (section 5) |
| Green LED LD2 | blinking | program not running: flash again, press RESET |
| Console shows the banner after RESET | `=== STM32 Embedded Sensor Gateway ...` | wrong serial port or baud rate (115200) |
| ESP32 Serial Monitor | `I2C slave ready`, `SPI slave ready` | ESP32 sketch not uploaded, or wrong USB port on the ESP32 (use "UART") |

### Step 1: ask the board (console)
- `status` → which sensor is ONLINE/OFFLINE, how many good/bad readings.
- `diag` → why it restarted last time, last crash, timing, and **error
  counters per bus**. The counters tell you *what kind* of problem it is:

| Counter in `diag` rising | Most likely cause | Next step |
|---|---|---|
| i2c `timeout` or `hal_err` | wire loose, SDA/SCL swapped, no common GND, ESP32 not running | `scan` should list `0x48`; check D14/D15 wiring |
| i2c `busy` | bus stuck LOW | `i2creset`, and look at SDA with the analyser (Lab 2) |
| i2c `range` | data arrives but is nonsense | ESP32 sketch / register map |
| spi `header` (only that) | SPI mode wrong, or data shifted | `spi` shows raw bytes; first should be `A5` (Lab 3) |
| spi `checksum` | single bits flip: long/loose wires | shorter wires, check GND |
| spi `missed` | frames skipped | ESP32 too slow, or the rate is too high |
| uart `overrun` | characters arrived too fast | handled automatically; Lab 4 explains it |

### Step 2: ask the other side (ESP32 Serial Monitor)
If the ESP32 says `I2C reads=0`, the Nucleo's requests never reached it:
wiring. If the counts go up but the Nucleo still reports errors, the bytes
are getting corrupted on the way: mode, speed, or wiring quality.

### Step 3: look at the wires (logic analyser)
Use the one-cable routine from section 5.
1. PulseView → connect to the device (driver "fx2lafw" for the common 8-ch
   24 MHz analysers).
2. Sample rate **8 MHz** or higher, record **1 second**.
3. Add decoders: I²C (SCL = D0, SDA = D1), SPI (CLK = D3, MOSI = D4,
   MISO = D5, CS = D2, mode 0), UART (RX = D6, 115200).
4. Zoom into one I²C read: you should see address `48`, `ACK`, register,
   then the data bytes.
5. Zoom into one SPI frame: MISO should start with `A5`.

On a Mac with Apple Silicon: install PulseView from sigrok.org; the first
time, allow it under **System Settings → Privacy & Security**.

### Step 4: stop the program and look inside (debugger)
In STM32CubeIDE: set a breakpoint (double-click left of a line number), Debug
(the bug icon), then hover over variables or use the **Variables** view. For
crashes: **Window → Show View → Fault Analyzer**. Needs the cable in the
Nucleo (Phase A).

### Step 5: test the logic on the Mac (no board at all)
```bash
make -C tests                  # 49 unit tests of the pure-logic modules
python -m pytest tools/host -q # tests of the Python bridge
```
If a test fails, the bug is in the logic, not in the wiring.

---

## 9. The labs, the easy way

Each lab creates a bug on purpose. Full commands are in
`docs/debugging-labs.md`; here is what to do and what you should notice.

| Lab | You do | You should see | Cable phase |
|---|---|---|---|
| 1 Crash record | `fault busread` | board restarts, banner shows `previous run ended in a HardFault`, a PC address; `addr2line` gives the line | A only |
| 2 I²C stuck | `rate 100` (Phase A), then move cable to analyser, trigger on SDA falling, press RESET several times | sometimes SDA stays LOW after the reset, then 9 clock pulses and SDA goes HIGH (the recovery) | A then B |
| 3 SPI mode | `spi mode 1` | `diag` header errors rise, LED blinks fast; in PulseView only mode 0 decoding shows `A5` | A then B |
| 4 Deaf console | `fault uart`, type during the next second | console stops answering; press B1 → `UART RX re-armed` | A only |
| 5 Watchdog | `fault hang` | after ~4 s the board restarts, banner says `independent watchdog` | A only |
| 6 Wrong temperature | change ADC sampling time in code (lab sheet) | `mcu=` jumps far away from room temperature | A only |
| 7 Where time goes | `diag` with different `format` | the JSON line takes longest to send | A only |

**Lab 3 without the console** (if the Nucleo restarts when you move the
cable): make the ESP32 the "wrong" side instead. In the ESP32 sketch change
`slv.mode = 0;` to `slv.mode = 1;`, upload it through the ESP32's own cable.
Same bug, seen from the other end. Change it back afterwards.

---

## 10. What is real, what is simulated (be honest in interviews)

| Result | Status |
|---|---|
| 49 unit tests, coverage, cppcheck, firmware size | real, run on a PC / in GitHub |
| Crash record decoding | real code, run on **QEMU** (an emulated Cortex-M4), not on the board |
| SPI bit-shift effect | **simulation** on the PC |
| I²C recovery time, watchdog time, ADC sampling time | **calculated** from datasheets |
| Waveform screenshots and on-board numbers | **still to do on your bench.** Add them to `docs/images/` and the README once you have them, and never invent them |

A good interview sentence: *"Everything that can run without hardware is
tested automatically. The hardware-level checks have written procedures,
and I mark clearly which results are simulated and which are measured."*

---

## 11. Likely interview questions, with simple answers

- **Why emulate sensors with an ESP32?** I did not have the modules, and it
  lets me control and break the sensor on purpose. The STM32 code is the
  same as for a real chip.
- **Why are your interrupts so short?** Long interrupts block everything
  else and make timing unpredictable. The ISR sets a flag, the main loop
  does the work.
- **How do you find where a crash happened without a debugger?** The fault
  handler stores the program counter in backup SRAM, prints it after reset,
  and `addr2line` turns it into file and line.
- **What happens if an I²C slave holds SDA low?** The master clocks SCL up to
  9 times until the slave releases SDA, then sends a STOP and re-initialises
  the peripheral.
- **How do you know SPI data is valid?** Fixed header, sequence counter,
  XOR checksum, and a range check, in that order.
- **No pull-up resistors on I²C?** I use the internal pull-ups of both chips
  (about 20 kΩ together). That is fine for 100 kHz on short wires, not for a
  real product.

# Wiring

> **Golden rules:** unplug USB while you change wires. Connect **GND to GND**
> between the boards. Never connect the 3V3 pins of the two boards together:
> each board is powered by its own USB cable.

## Parts used

The whole setup is built from these parts only (no resistors, no extra sensors):

| Part | Used for |
|---|---|
| NUCLEO-F446RE | the gateway (on-board ST-LINK = flashing, GDB and USB serial) |
| ESP32-S3 DevKit | emulates the I²C and the SPI sensor |
| NPN transistor (e.g. BC547 / 2N2222 / 2N3904) | temperature sensor (base-emitter junction) |
| Ceramic capacitor, ~100 nF | noise filter on the transistor sensor |
| Breadboard + jumper wires | connections |
| USB logic analyser (8 ch) + PulseView | looking at I²C, SPI, CS timing |

## Pin map

| Signal | NUCLEO-F446RE pin | Where on the Nucleo | ESP32-S3-DevKitC-1 | Notes |
|---|---|---|---|---|
| I2C SCL | PB8 | Arduino header **D15** (CN5) | GPIO9 | internal pull-ups on both boards |
| I2C SDA | PB9 | Arduino header **D14** (CN5) | GPIO8 | internal pull-ups on both boards |
| SPI CS | PB12 | Morpho **CN10 pin 16** | GPIO10 | |
| SPI SCK | PB13 | Morpho **CN10 pin 30** | GPIO12 | |
| SPI MISO | PB14 | Morpho **CN10 pin 28** | GPIO13 | ESP32 → STM32 |
| SPI MOSI | PB15 | Morpho **CN10 pin 26** | GPIO11 | STM32 → ESP32 |
| Transistor sensor | PA0 | Arduino header **A0** (CN8) | - | see circuit below |
| Sensor bias | PA4 | Arduino header **A2** (CN8) | - | GPIO input with internal pull-up |
| Aux / ADC self-test | PA1 | Arduino header **A1** (CN8) | - | jumper to GND or 3V3 |
| Ground | GND | CN6 GND | GND | **mandatory** |

Morpho pin numbers come from ST user manual UM1724. Always double-check
the small labels printed next to the pins on your board.

## Circuits on the breadboard

```
 Transistor temperature sensor            Aux input (ADC self-test)
 (diode-connected NPN)

 PA4 (A2, input + internal pull-up ~40k)   PA1 (A1) ──── jumper to GND   -> aux ≈ 0 mV
        │                                           └── or to 3V3     -> aux ≈ vdda
        ├──────────── PA0 (A0)
        │
   C ───┴─── B      (collector and base joined)
        NPN
        E
        │       ┬ 100 nF (PA0 to GND)
       GND      ┴
```

* **Transistor sensor:** collector and base are tied together, so the
  transistor behaves like a diode. PA4 is configured as an input with its
  internal pull-up (30-50 kΩ), which feeds roughly 50-90 µA into the
  junction. The base-emitter voltage (about 0.6 V) falls by about 2 mV for
  every +1 °C. Warm the transistor between your fingers and watch `diode=`
  change; use `cal <°C>` to set the reference point. The capacitor filters
  noise.
  (Pin order differs by part: BC547 is C-B-E, 2N2222/2N3904 are E-B-C
  looking at the flat side. Check your datasheet.)
* **Aux input:** with no resistors, PA1 is used as an ADC self-test. On GND
  it must read close to 0 mV, on 3V3 it must read close to `vdda`, which
  checks the VREFINT-based VDDA calculation end to end.
* **I²C pull-ups:** there are no resistors, so the firmware enables the
  internal pull-ups on PB8/PB9 and the ESP32 sketch enables its own. Together
  they are about 20 kΩ, enough for 100 kHz on short jumper wires. If you see
  NACKs or timeouts in `diag`, use shorter wires or drop the bus to 50 kHz.

## Logic analyser hookup (8-channel USB analyser + PulseView)

| Channel | Signal | PulseView decoder |
|---|---|---|
| D0 | SCL (PB8) | I²C: SCL = D0, SDA = D1 |
| D1 | SDA (PB9) | |
| D2 | CS (PB12) | SPI: CLK = D3, MOSI = D4, MISO = D5, CS# = D2, mode 0 |
| D3 | SCK (PB13) | |
| D4 | MOSI (PB15) | |
| D5 | MISO (PB14) | |
| GND | GND | - |

Sample rate: at least **8 MHz** (SPI runs at 1.31 MHz). Capture 1 s, then add
the I²C and SPI decoders. Save screenshots into `docs/images/`.

# Wiring

> **Bench rules I follow:** USB unplugged while rewiring, **GND to GND**
> between the boards, and the 3V3 pins of the two boards are never tied
> together.

## Parts used

The whole setup uses only these parts (no resistors, no extra sensor modules):

| Part | Used for |
|---|---|
| NUCLEO-F446RE | the gateway (on-board ST-LINK = flashing, GDB and USB serial) |
| 2N2222 NPN transistor (BC547 / 2N3904 work too) | temperature sensor (base-emitter junction) |
| Ceramic capacitor, ~100 nF | optional noise filter on the transistor sensor (not fitted in my recordings) |
| Breadboard + jumper wires | connections |
| USB logic analyser (8 ch) + PulseView | looking at I²C, SPI, CS timing |

## Pin map

| Signal | NUCLEO-F446RE pin | Where on the Nucleo | Notes |
|---|---|---|---|
| I2C SCL | PB8 | Arduino header **D15** (CN5) | internal pull-up |
| I2C SDA | PB9 | Arduino header **D14** (CN5) | internal pull-up |
| SPI CS | PB12 | Morpho **CN10 pin 16** | |
| SPI SCK | PB13 | Morpho **CN10 pin 30** | |
| SPI MISO | PB14 | Morpho **CN10 pin 28** | sensor → STM32 |
| SPI MOSI | PB15 | Morpho **CN10 pin 26** | STM32 → sensor |
| Transistor sensor | PA0 | Arduino header **A0** (CN8) | see circuit below |
| Sensor bias | PA4 | Arduino header **A2** (CN8) | GPIO input with internal pull-up |
| Aux / ADC self-test | PA1 | Arduino header **A1** (CN8) | jumper to GND or 3V3 |
| Ground | GND | CN6 GND | **mandatory** |

Morpho pin numbers are from ST user manual UM1724 and match the labels
printed on the board.

## My bench

| | |
|---|---|
| ![Nucleo and breadboard from above](images/bench/bench-overview.jpg) | ![Nucleo close-up with the wires in CN6/CN8](images/bench/bench-board-closeup.jpg) |
| Whole bench: NUCLEO-F446RE on USB, 2N2222 on the breadboard. | The wires go into the CN6/CN8 headers: A0, A2 and GND. |
| ![Bench from the side](images/bench/bench-top.jpg) | ![Wiring to the transistor](images/bench/bench-wiring.jpg) |
| The red wire is the base-collector link of the transistor. | Powered from the USB cable and running. |

No capacitor was fitted when I took these photos. The photos are my own,
resized, with brightness and contrast adjusted and metadata removed.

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
  every +1 °C. Warming the transistor between two fingers is enough to see
  `diode=` move; `cal <°C>` sets the reference point. The optional capacitor
  filters noise; without it my readings vary by about ±2 mV.
* **Why the absolute value is not exact:** the internal pull-up is specified
  as 30-50 kΩ, and it changes from chip to chip and with temperature, so the
  bias current (and with it the 0 °C point of the junction) is not known
  precisely. The change of about -2 mV/°C depends much less on the current,
  which is why I only use the change.
  (Pin order differs by part: BC547 is C-B-E, 2N2222/2N3904 are E-B-C
  looking at the flat side.)
* **Aux input:** with no resistors, PA1 is used as an ADC self-test. On GND
  it must read close to 0 mV, on 3V3 it must read close to `vdda`, which
  checks the VREFINT-based VDDA calculation end to end.
* **I²C pull-ups:** there are no resistors, so the firmware enables the
  internal pull-ups on PB8/PB9 (30-50 kΩ). That is enough to idle the bus and
  to test the error paths; for a real sensor module at 100 kHz I would rely
  on the module's own pull-ups.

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

Sample rate: at least **8 MHz** (SPI runs at 1.31 MHz), 1 s captures with
the I²C and SPI decoders. Screenshots go into `docs/images/`.

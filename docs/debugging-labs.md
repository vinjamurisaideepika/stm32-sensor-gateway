# Debugging labs: step by step

Every failure described in the README can be triggered on purpose, so it can
be watched, measured and explained. This page has the exact steps and the
tool commands. Fill the **Observed** lines with what *your* board shows, and
save screenshots into `docs/images/` with the file names given.

Setup for all labs: NUCLEO-F446RE + ESP32-S3 wired as in [wiring.md](wiring.md),
serial terminal at 115200 baud, logic analyser hooked up as in the wiring table.

---

## Tool cheat sheet

### Serial console
```
diag            reset cause, boot count, stored HardFault, timing, error counters
spi             last raw SPI frame in hex
scan            I2C address scan
```

### GDB with OpenOCD (outside STM32CubeIDE)
```bash
openocd -f board/st_nucleo_f4.cfg                      # terminal 1
arm-none-eabi-gdb tools/ci/build/firmware.elf          # terminal 2
(gdb) target extended-remote :3333
(gdb) monitor reset halt
(gdb) break diag_hardfault_c
(gdb) continue
# ... trigger the fault, GDB stops in the handler (the code also BKPTs) ...
(gdb) p/x *frame@8                         # r0 r1 r2 r3 r12 lr pc xpsr
(gdb) info symbol frame[6]                 # function that faulted
(gdb) list *frame[6]                       # source line that faulted
(gdb) p/x *(uint32_t *)0xE000ED28          # CFSR
(gdb) p/x *(uint32_t *)0xE000ED2C          # HFSR
(gdb) p/x *(uint32_t *)0xE000ED38          # BFAR
```
In STM32CubeIDE the same is available through **Window → Show View →
Fault Analyzer** and the **SFRs** view.

### addr2line (no debugger at all)
```bash
arm-none-eabi-addr2line -f -e tools/ci/build/firmware.elf 0x08001234
```

### PulseView
Decoders: I²C (SCL=D0, SDA=D1), SPI (CLK=D3, MOSI=D4, MISO=D5, CS#=D2, mode 0).
Sample at ≥ 8 MHz. Use a trigger on the falling edge of CS (D2) or SDA (D1).

---

## Lab 1 - HardFault post-mortem without a debugger

1. `fault busread` - the board resets. The boot banner prints
   `!!! previous run ended in a HardFault` with CFSR/HFSR decoded.
2. Copy the printed PC into `addr2line`. It should point at the read in
   `diag_inject()`. (If no fault happens at all, the address used by
   `DIAG_INVALID_ADDR` is mapped on your chip: pick another reserved
   address from the memory map in RM0390.)
3. `clearfault`, then `fault buswrite`. Compare: CFSR now shows
   `IMPRECISERR`, BFAR is not valid, and the PC points *after* the store.
4. Optional: with the debugger attached, run step 3 again and look at the
   instruction at the stacked PC (`x/4i frame[6]-4`): the store is before it.
5. Optional: add `SCnSCB->ACTLR |= SCnSCB_ACTLR_DISDEFWBUF_Msk;` to
   `diag_init()`, rebuild, repeat step 3: the fault becomes precise.

Observed:
- busread → CFSR = `TODO`, BFAR = `TODO`, addr2line → `TODO`
- buswrite → CFSR = `TODO`, PC points to `TODO`
- Screenshot: `docs/images/lab1-hardfault-boot.png`

## Lab 2 - I²C bus stuck low after a reset

1. `rate 100` so I²C reads happen 10 times per second.
2. Trigger the analyser on SDA falling, then press the black RESET button on
   the Nucleo a few times. Sooner or later the reset lands in the middle of a
   read byte.
3. In the capture: the MCU stops clocking in the middle of a byte. If the
   slave was sending a 0 bit at that moment it keeps SDA low, waiting for
   SCL. (The ESP32 slave may also time out and let go by itself - note which
   one you see.) After boot, `[i2c] SDA held low at boot` and `diag` show the
   recovery.
4. Optional: comment out the recovery call in `vsensor_i2c_init()`/`vsensor_i2c_read()`,
   rebuild, repeat: the sensor stays OFFLINE and `diag` shows `busy` rising.
5. `i2creset` runs the recovery sequence manually; capture the 9 clocks + STOP.

Observed:
- Resets until the bus got stuck: `TODO`
- Boot log line: `TODO`
- Screenshots: `docs/images/lab2-sda-stuck.png`, `docs/images/lab2-recovery.png`

## Lab 3 - SPI mode mismatch

1. `spi` - note a good frame: `A5 <seq> ... <xor>`.
2. `spi mode 1` (CPHA = 1, the ESP32 still runs mode 0).
3. `diag` shows `header` errors rising, the SPI sensor goes OFFLINE after
   3 bad frames, LED blinks fast. `spi` shows the shifted bytes.
4. In PulseView decode once with mode 0 and once with mode 1: the same
   waveform decodes to different bytes.
5. `spi mode 0` - the sensor comes back ONLINE within 2 s (retry period).

Variation: set `VSENSOR_SPI_CS_SETUP_US` to `0`, rebuild, and check whether
the ESP32 slave still answers in time. Measure CS↓ → first SCK edge.

Observed:
- Raw frame in mode 1: `TODO`
- CS-to-SCK delay at 10 µs setting: `TODO µs`, at 0: `TODO µs`, errors: `TODO`
- Screenshot: `docs/images/lab3-spi-mode.png`

## Lab 4 - Console goes deaf after a UART overrun

1. `fault uart` - re-arming is disabled and interrupts are blocked for 1 s.
2. Type a few characters during that second.
3. The console stops echoing: the 2nd byte overran the 1st (ORE), the HAL
   aborted interrupt reception and nobody restarted it.
4. Press **B1** (blue button) - `[button] UART RX re-armed`.
5. `diag` → `uart: ... errors=1 overrun=1 ... last_err=0x8` (`HAL_UART_ERROR_ORE`).

Real-life version of the same bug: stop at a breakpoint, type in the
terminal, continue. Without the fix the console is dead from then on.

Observed:
- `diag` uart line: `TODO`

## Lab 5 - Watchdog, and why breakpoints used to reset the board

1. `fault hang` - after ~4 s the board resets; banner says
   `reset cause: independent watchdog`.
2. Remove the `DBGMCU->APB1FZ` line in `diag_init()`, rebuild, set a
   breakpoint in `app_loop()` and wait 5 s at the breakpoint: the target
   resets under the debugger. Put the line back.

Observed:
- Time from `fault hang` to reset: `TODO s` (LSI tolerance: 17-47 kHz)

## Lab 6 - Internal temperature sensor reads far too high/low

1. Note `mcu=` in the text output (room temperature + a few degrees is normal
   for the die).
2. In `drv_adc_sensors.c` change the TEMPSENSOR sampling time from
   `ADC_SAMPLETIME_480CYCLES` to `ADC_SAMPLETIME_3CYCLES`, rebuild, compare.
3. The datasheet requires ≥ 10 µs sampling for the sensor; 3 cycles at 21 MHz
   is 0.14 µs, so the sample capacitor does not settle.

Observed:
- 480 cycles: `TODO °C`, 3 cycles: `TODO °C`

## Lab 7 - Where does the time go? (DWT cycle counter)

1. `diag` → `timing: sample X us (max Y), output Z us`.
2. Compare `format text` vs `format json` and `rate 100` vs `rate 1000`.
3. At 115200 baud one character takes ~87 µs, so a 200-character line blocks
   the main loop for ~17 ms. That is the motivation for UART TX via DMA
   (roadmap).

Observed:
- sample: `TODO µs`, text output: `TODO µs`, json output: `TODO µs`

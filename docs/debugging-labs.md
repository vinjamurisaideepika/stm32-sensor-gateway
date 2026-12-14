# Debugging labs

I built every failure described in the README so that it can be triggered
on purpose, watched, measured and explained. This page is my lab procedure:
the exact steps and tool commands for each case. Each lab ends with its
**Status**: what I have already verified in QEMU, in the host simulation or
by calculation, and what is still in hardware validation (board + logic
analyser).

Setup for all labs: NUCLEO-F446RE wired as in [wiring.md](wiring.md),
serial terminal at 115200 baud, logic analyser hooked up as in the wiring table.

---

## Tools and commands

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
   `diag_inject()`. (`DIAG_INVALID_ADDR` = 0x20100000 lies past the end of the
   128 KB SRAM in a reserved part of the RM0390 memory map, so the read
   raises a precise bus fault.)
3. `clearfault`, then `fault buswrite`. Compare: CFSR now shows
   `IMPRECISERR`, BFAR is not valid, and the PC points *after* the store.
4. With the debugger attached, repeat step 3 and disassemble around the
   stacked PC (`x/4i frame[6]-4`): the guilty store is the instruction before it.
5. Add `SCnSCB->ACTLR |= SCnSCB_ACTLR_DISDEFWBUF_Msk;` to `diag_init()`,
   rebuild, repeat step 3: with the write buffer disabled the fault becomes
   precise and BFAR is valid again.

Status:
- QEMU (emulated Cortex-M4, `make -C tools/sim/qemu_fault run`):
  busread → `CFSR=0x00008200 FORCED PRECISERR BFARVALID`, `BFAR=0x60000000`,
  addr2line → the faulting line. div0 → `DIVBYZERO`, undef → `UNDEFINSTR`.
  Full log: [evidence/qemu-hardfault.txt](evidence/qemu-hardfault.txt).
- QEMU has no write buffer, so buswrite is precise there.
- Board ([board log](evidence/board-2026-12-14.txt)): steps 1-3 done.
  busread → `PRECISERR BFARVALID`, `BFAR=0x20100000`, addr2line →
  `diag_inject diag.c:233`. buswrite → `IMPRECISERR`, no BFAR,
  `PC=0x080014DC`; objdump shows the failing `str r3, [r2]` at `0x080014FC`
  plus two more executed instructions (branch, `movs r0, #1`) before the
  fault was taken. R2/R3 still hold the address and `0xDEADBEEF`.
- Not done yet: step 4 under GDB and step 5 (DISDEFWBUF).

## Lab 2 - I²C bus stuck low after a reset

This lab needs an I²C slave on the bus. Without one, I hold SDA low with a
jumper to GND to test the detection and recovery path (see Status).

1. `rate 100` so I²C reads happen 10 times per second.
2. Trigger the analyser on SDA falling, then press the black RESET button on
   the Nucleo a few times. Sooner or later the reset lands in the middle of a
   read byte.
3. In the capture: the MCU stops clocking in the middle of a byte. If the
   slave was sending a 0 bit at that moment it keeps SDA low, waiting for
   SCL. (Some slaves instead time out and release SDA by themselves; the
   capture shows which of the two happens.) After boot, `[i2c] SDA held low at boot` and `diag` show the
   recovery.
4. Control run: comment out the recovery call in `vsensor_i2c_init()`/`vsensor_i2c_read()`,
   rebuild, repeat: the sensor stays OFFLINE and `diag` shows `busy` rising.
5. `i2creset` runs the recovery sequence manually; capture the 9 clocks + STOP.

Status:
- Calculated: recovery takes at most 9 × 10 µs + STOP ≈ 0.1 ms.
- Hardware validation in progress: captures of SDA stuck low and of the
  recovery clocks.

## Lab 3 - SPI mode mismatch

Steps 1-5 need an SPI slave that sends the framed data; the host simulation
covers them. The CS→SCK measurement only needs the master side.

1. `spi` - note a good frame: `A5 <seq> ... <xor>`.
2. `spi mode 1` (CPHA = 1, the sensor still runs mode 0).
3. `diag` shows `header` errors rising, the SPI sensor goes OFFLINE after
   3 bad frames, LED blinks fast. `spi` shows the shifted bytes.
4. In PulseView decode once with mode 0 and once with mode 1: the same
   waveform decodes to different bytes.
5. `spi mode 0` - the sensor comes back ONLINE within 2 s (retry period).

Variation: set `VSENSOR_SPI_CS_SETUP_US` to `0`, rebuild, and check whether
the slave still answers in time. Measure CS↓ → first SCK edge.

Status:
- Simulation (`tools/sim/gateway_sim.c`, MISO shifted by one bit for 5 s):
  5 frames rejected as bad-header, 0 checksum errors, OFFLINE after 3,
  ONLINE on the first retry after the fix; the host bridge counted 5 lost
  frames. Header `0xA5` becomes `0x4A`/`0x4B`. Plot: `images/sim-gateway.png`.
- Hardware validation in progress: CS-to-SCK delay with 10 µs and 0 µs setup.

## Lab 4 - Console goes deaf after a UART overrun

1. `fault uart` - re-arming is disabled and interrupts are blocked for 1 s.
2. Type a few characters during that second.
3. The console stops echoing: the 2nd byte overran the 1st (ORE), the HAL
   aborted interrupt reception and nobody restarted it.
4. Press **B1** (blue button) - `[button] UART RX re-armed`.
5. `diag` → `uart: ... errors=1 overrun=1 ... last_err=0x8` (`HAL_UART_ERROR_ORE`).

Real-life version of the same bug: stop at a breakpoint, type in the
terminal, continue. Without the fix the console is dead from then on.

Status:
- Checked in the HAL source: `HAL_UART_IRQHandler()` calls
  `UART_EndRxTransfer()` on `HAL_UART_ERROR_ORE` before the error callback.
- Hardware validation in progress: `diag` uart counters after the lab
  (the console going deaf was seen on the board, but no `diag` output was
  captured yet).

## Lab 5 - Watchdog, and why breakpoints used to reset the board

1. `fault hang` - after ~4 s the board resets; banner says
   `reset cause: independent watchdog`.
2. Remove the `DBGMCU->APB1FZ` line in `diag_init()`, rebuild, set a
   breakpoint in `app_loop()` and wait 5 s at the breakpoint: the target
   resets under the debugger. Put the line back.

Status:
- Calculated: 4.0 s at 32 kHz LSI, range 2.7 s (47 kHz) to 7.5 s (17 kHz).
- Board: step 1 done. The board resets by itself and prints
  `reset cause: independent watchdog`. Hand-timed with a phone stopwatch
  from the command to LD2 blinking again: 6.4 s (one run, includes reboot
  and reaction time), consistent with the range above but not a precise
  timeout measurement. Step 2 not done yet.

## Lab 6 - Internal temperature sensor sampling time

1. Note `mcu=` in the text output (room temperature + a few degrees is normal
   for the die).
2. In `drv_adc_sensors.c` change the TEMPSENSOR sampling time from
   `ADC_SAMPLETIME_480CYCLES` to `ADC_SAMPLETIME_3CYCLES`, rebuild, compare.
3. The datasheet requires ≥ 10 µs sampling for the sensor; 3 cycles at 21 MHz
   is 0.14 µs, far below the spec.
4. Set `OVERSAMPLE` to `1` and compare again, so the 8-sample average cannot
   hide a slow first conversion. Restore both lines afterwards.

Status:
- Calculated: 3 cycles at 21 MHz = 0.14 µs, 480 cycles = 22.9 µs (need ≥ 10 µs).
- Unit test `test_mcu_temp_compensates_vdda` checks the VDDA correction.
- Board ([board log](evidence/board-2026-12-14.txt)): no measurable
  difference at room temperature. 480 cycles: 29.7–30.3 °C, 3 cycles:
  30.3–30.7 °C. Repeated with `OVERSAMPLE 1` to rule out the averaging
  hiding a slow first conversion: 29.7–30.3 °C. On this chip the short
  sampling time does not visibly break the reading; ≥ 10 µs is the
  condition for ST's guaranteed accuracy.

## Lab 7 - Where does the time go? (DWT cycle counter)

1. `diag` → `timing: sample X us (max Y), output Z us`.
2. Compare `format text` vs `format json` and `rate 100` vs `rate 1000`.
3. At 115200 baud one character takes ~87 µs, so a 200-character line blocks
   the main loop for ~17 ms (JSON: 184 chars = 16 ms, measured length). That is the motivation for UART TX via DMA
   (roadmap).

Status:
- Host run (`tools/sim/line_timing.c`): text line 125 chars = 10.9 ms,
  CSV 64 = 5.6 ms, JSON 184 = 16.0 ms at 115200 baud
  ([evidence/line-timing.txt](evidence/line-timing.txt)).
- Board, both digital sensors offline: `timing: sample 1985 us (max 2163),
  output 8474 us (max 8480)`. The 95-character text line + CRLF takes
  8.47 ms against 97 × 86.8 µs = 8.42 ms calculated. Format/rate comparison
  are still to do.

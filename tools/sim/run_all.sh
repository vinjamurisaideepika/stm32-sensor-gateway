#!/usr/bin/env bash
# Regenerates everything in docs/evidence/ and the simulation plot.
# Needs: gcc, arm-none-eabi-gcc (+ HAL in tools/ci/vendor), qemu-system-arm,
#        cppcheck, python3 with matplotlib.
set -euo pipefail
cd "$(dirname "$0")/../.."
OUT=docs/evidence
mkdir -p "$OUT" build/sim
INC=firmware/stm32/Core/Inc
SRC=firmware/stm32/Core/Src/app

echo ">> firmware build"
make -C tools/ci clean > /dev/null
make -C tools/ci -j"$(nproc)" > build/sim/fw.log 2>&1
grep -A2 "Memory region" build/sim/fw.log > "$OUT/firmware-size.txt"
arm-none-eabi-size tools/ci/build/firmware.elf >> "$OUT/firmware-size.txt"

echo ">> unit tests"
make -C tests --no-print-directory 2>&1 | grep -v "^cc \|^mkdir" > "$OUT/unit-tests.txt"
make -C tests --no-print-directory coverage 2>&1 | grep -v "^cd \|^make" > "$OUT/coverage.txt"

echo ">> cppcheck"
cppcheck --enable=warning,style,performance,portability --std=c11 --inline-suppr \
  --error-exitcode=1 --suppress=missingIncludeSystem -q -I "$INC" "$SRC" \
  > "$OUT/cppcheck.txt" 2>&1 && echo "cppcheck: 0 findings" >> "$OUT/cppcheck.txt"

echo ">> HardFault harness in QEMU"
make -C tools/sim/qemu_fault --no-print-directory run 2>/dev/null | grep -v "^arm-none-eabi-gcc" \
  > "$OUT/qemu-hardfault.txt"

echo ">> gateway simulation"
gcc -std=c11 -O1 -I"$INC" tools/sim/gateway_sim.c "$SRC"/vsensor_codec.c "$SRC"/sensor_health.c \
  "$SRC"/telemetry.c "$SRC"/fixed_point.c -lm -o build/sim/gateway_sim
gcc -std=c11 -O1 -I"$INC" tools/sim/line_timing.c "$SRC"/telemetry.c "$SRC"/fixed_point.c \
  -o build/sim/line_timing
build/sim/gateway_sim > build/sim/sim.log 2> "$OUT/gateway-sim-summary.txt"
python3 tools/host/gateway_bridge.py --replay build/sim/sim.log --csv build/sim/sim.csv \
  2> "$OUT/gateway-bridge-replay.txt"
python3 tools/sim/plot_sim.py build/sim/sim.csv docs/images/sim-gateway.png
build/sim/line_timing > "$OUT/line-timing.txt"
head -3 build/sim/sim.log > "$OUT/json-sample.txt"

echo ">> done: $OUT"

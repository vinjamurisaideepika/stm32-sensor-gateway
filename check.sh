#!/usr/bin/env bash
# Runs every check that CI runs, locally. Stops at the first failure.
#   ./check.sh
set -euo pipefail
cd "$(dirname "$0")"

echo ">> host unit tests (ASan + UBSan)"
make -C tests --no-print-directory
make -C tests --no-print-directory coverage

echo ">> host bridge tests"
python3 -m pytest tools/host -q

if command -v cppcheck >/dev/null; then
  echo ">> cppcheck"
  cppcheck --enable=warning,style,performance,portability --std=c11 --inline-suppr \
    --error-exitcode=1 --suppress=missingIncludeSystem -q \
    -I firmware/stm32/Core/Inc firmware/stm32/Core/Src/app
fi

if command -v arm-none-eabi-gcc >/dev/null; then
  echo ">> firmware cross-build"
  make -C tools/ci --no-print-directory deps
  make -C tools/ci --no-print-directory -j"$(getconf _NPROCESSORS_ONLN)"
else
  echo ">> arm-none-eabi-gcc not found, skipping the firmware build"
fi
echo ">> all checks passed"

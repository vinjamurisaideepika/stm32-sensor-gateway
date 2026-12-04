# Host unit tests for the hardware-independent firmware modules.
#
#   make            build + run with AddressSanitizer and UBSan
#   make coverage   line coverage report (needs gcov)
#
# Runs on any Linux/macOS machine with gcc or clang; no board needed.
APP      := ../firmware/stm32/Core
CC       ?= gcc
CFLAGS   := -std=c11 -g -O1 -Wall -Wextra -Werror -Wconversion -Wno-sign-conversion \
            -I$(APP)/Inc -I.
SANITIZE := -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer

# Only the pure modules: no HAL headers allowed in these files.
UNITS := ring_buffer fixed_point adc_math vsensor_codec sensor_health telemetry fault_decode
SRCS  := $(addprefix $(APP)/Src/app/,$(addsuffix .c,$(UNITS))) \
         $(addprefix test_,$(addsuffix .c,$(UNITS))) test_main.c

BUILD := build

all: test

$(BUILD):
	mkdir -p $@

$(BUILD)/run_tests: $(SRCS) $(wildcard $(APP)/Inc/app/*.h) test_framework.h | $(BUILD)
	$(CC) $(CFLAGS) $(SANITIZE) $(SRCS) -o $@

test: $(BUILD)/run_tests
	./$(BUILD)/run_tests

coverage: | $(BUILD)
	cd $(BUILD) && rm -f *.gcda && $(CC) $(CFLAGS:-I%=-I../%) --coverage -O0 $(addprefix ../,$(SRCS)) -o run_cov
	cd $(BUILD) && ./run_cov > /dev/null && gcov -n *.gcno | grep -A1 "File '.*Src/app/" | grep -v "^--"

clean:
	rm -rf $(BUILD) *.gcov

.PHONY: all test coverage clean

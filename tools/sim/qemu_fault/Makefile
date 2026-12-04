# HardFault harness on an emulated Cortex-M4 (needs qemu-system-arm).
#   make run    builds and runs the four faults, prints decoded records
APP     := ../../../firmware/stm32/Core
CC      := arm-none-eabi-gcc
CFLAGS  := -mcpu=cortex-m4 -mthumb -O1 -g -std=c11 -Wall -I$(APP)/Inc
LDFLAGS := --specs=rdimon.specs -Wl,-Tmps2.ld
QEMU    := timeout 10 qemu-system-arm -M mps2-an386 -nographic -semihosting -kernel
NAMES   := 1:busread 2:buswrite 3:div0 4:undef

all: build/fault1.elf build/fault2.elf build/fault3.elf build/fault4.elf

build/fault%.elf: harness.c startup.c mps2.ld $(APP)/Src/app/fault_decode.c
	@mkdir -p build
	$(CC) $(CFLAGS) -DFAULT=$* harness.c startup.c $(APP)/Src/app/fault_decode.c $(LDFLAGS) -o $@

run: all
	@for nm in $(NAMES); do \
	  n=$${nm%%:*}; echo "fault $${nm#*:}"; \
	  out=$$($(QEMU) build/fault$$n.elf); echo "$$out"; \
	  pc=$$(echo "$$out" | sed -n 's/.*PC=\(0x[0-9A-F]*\).*/\1/p'); \
	  [ -n "$$pc" ] && arm-none-eabi-addr2line -f -s -e build/fault$$n.elf $$pc | paste -sd' ' | sed 's/^/  addr2line: /'; \
	  echo; \
	done

clean:
	rm -rf build

.PHONY: all run clean

/* Minimal vector table + reset for QEMU mps2-an386. */
#include <stdint.h>

extern uint32_t __stack_top, __data_load__, __data_start__, __data_end__;
void _start(void); /* newlib crt0: zeroes .bss, runs init, calls main */
void HardFault_Handler(void);

static void Default_Handler(void) { for (;;) { } }

void Reset_Handler(void)
{
    uint32_t *s = &__data_load__;
    uint32_t *d = &__data_start__;
    while (d < &__data_end__) {
        *d++ = *s++;
    }
    _start();
}

__attribute__((section(".vectors"), used))
const void *vectors[16] = {
    &__stack_top, Reset_Handler, Default_Handler, HardFault_Handler,
    Default_Handler, Default_Handler, Default_Handler, 0, 0, 0, 0,
    Default_Handler, Default_Handler, 0, Default_Handler, Default_Handler,
};

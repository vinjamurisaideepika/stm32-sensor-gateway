/*
 * QEMU fault harness (mps2-an386, Cortex-M4).
 *
 * Uses the same naked HardFault entry as app/diag.c on an emulated
 * Cortex-M4, triggers one fault (chosen with -DFAULT=n) and prints the
 * captured frame decoded by the firmware's fault_decode.c via semihosting.
 * No STM32 peripherals are involved.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "app/fault_decode.h"

#define SCB_CCR   (*(volatile uint32_t *)0xE000ED14u)
#define SCB_CFSR  (*(volatile uint32_t *)0xE000ED28u)
#define SCB_HFSR  (*(volatile uint32_t *)0xE000ED2Cu)
#define SCB_BFAR  (*(volatile uint32_t *)0xE000ED38u)
#define CCR_DIV_0_TRP (1u << 4)

#ifndef BAD_ADDR
#define BAD_ADDR 0x60000000u
#endif

void fault_c(const uint32_t *frame, uint32_t exc_return) __attribute__((used));

__attribute__((naked)) void HardFault_Handler(void)
{
    __asm volatile(
        "tst   lr, #4   \n"
        "ite   eq       \n"
        "mrseq r0, msp  \n"
        "mrsne r0, psp  \n"
        "mov   r1, lr   \n"
        "b     fault_c  \n");
}

void do_fault(void) __attribute__((noinline));
void do_fault(void)
{
#if FAULT == 1
    volatile uint32_t v = *(volatile uint32_t *)BAD_ADDR;
    (void)v;
#elif FAULT == 2
    *(volatile uint32_t *)BAD_ADDR = 0xDEADBEEFu;
#elif FAULT == 3
    volatile int32_t num = 42, den = 0;
    volatile int32_t q = num / den;
    (void)q;
#elif FAULT == 4
    __asm volatile(".hword 0xDE00");
#endif
}

void fault_c(const uint32_t *frame, uint32_t exc_return)
{
    char bits[160];
    uint32_t cfsr = SCB_CFSR, hfsr = SCB_HFSR;
    fault_describe(cfsr, hfsr, bits, sizeof bits);
    printf("  CFSR=0x%08lX HFSR=0x%08lX -> %s\n", (unsigned long)cfsr, (unsigned long)hfsr, bits);
    printf("  PC=0x%08lX LR=0x%08lX EXC_RETURN=0x%08lX\n",
           (unsigned long)frame[6], (unsigned long)frame[5], (unsigned long)exc_return);
    if (cfsr & FD_CFSR_BFARVALID) {
        printf("  BFAR=0x%08lX\n", (unsigned long)SCB_BFAR);
    }
    exit(0);
}

int main(void)
{
    SCB_CCR |= CCR_DIV_0_TRP;
    do_fault();
    printf("  no fault raised\n");
    return 1;
}

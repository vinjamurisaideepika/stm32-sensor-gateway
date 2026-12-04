/**
 * @file    diag.h
 * @brief   Debug and reliability support: the tools I want on every board.
 *
 *  - Reset cause:   read RCC_CSR at boot ("why did we reboot?")
 *  - HardFault:     capture the stacked registers + CFSR/HFSR/BFAR into
 *                   backup SRAM, reset, and print the report on the next boot
 *                   (a post-mortem without a debugger attached)
 *  - Watchdog:      IWDG driven by registers, frozen while the core is
 *                   halted by the debugger (otherwise every breakpoint resets)
 *  - Profiling:     DWT cycle counter for microsecond timing of the loop
 *  - Fault inject:  reproduce each failure on purpose from the console
 */
#ifndef APP_DIAG_H
#define APP_DIAG_H

#include "stm32f4xx_hal.h"
#include "app/fault_decode.h"
#include <stdbool.h>
#include <stdint.h>

#define DIAG_WDT_TIMEOUT_MS 4000u

typedef struct {
    uint32_t r0, r1, r2, r3, r12, lr, pc, xpsr; /* hardware-stacked frame */
    uint32_t exc_return;
    uint32_t cfsr, hfsr, mmfar, bfar;
} diag_fault_t;

/** Call first in app_init(): reset cause, DWT, backup SRAM, fault traps. */
void diag_init(void);

reset_cause_t diag_reset_cause(void);
uint32_t      diag_boot_count(void);

/** True if the previous run ended in a HardFault; copies the record. */
bool diag_last_fault(diag_fault_t *out);
void diag_clear_fault(void);
void diag_print_fault(const diag_fault_t *f);

void diag_wdt_start(uint32_t timeout_ms);
void diag_wdt_kick(void);

static inline uint32_t diag_cycles(void) { return DWT->CYCCNT; }
uint32_t diag_cycles_to_us(uint32_t cycles);
void     diag_delay_us(uint32_t us);

/**
 * Fault injection for the debugging labs in the README:
 *   busread  precise BusFault   (read from an unmapped address)
 *   buswrite imprecise BusFault (buffered write to an unmapped address)
 *   div0     UsageFault DIVBYZERO (escalates to HardFault)
 *   undef    UsageFault UNDEFINSTR
 *   hang     endless loop -> IWDG reset
 *   uart     UART RX stops being re-armed after an error
 * Returns false for an unknown name.
 */
bool diag_inject(const char *what);
void diag_print_inject_help(void);

/** Set by `fault uart`; cleared by the user button. */
extern volatile bool g_diag_uart_no_rearm;

#endif /* APP_DIAG_H */

/**
 * @file    fault_decode.h
 * @brief   Turns Cortex-M4 fault status registers and the RCC reset flags
 *          into readable text (pure C, unit-tested on the host).
 *
 * Bit positions are from the ARMv7-M Architecture Reference Manual (CFSR,
 * HFSR) and RM0390 section 6.3.21 (RCC_CSR) for the STM32F446.
 */
#ifndef APP_FAULT_DECODE_H
#define APP_FAULT_DECODE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* --- SCB->CFSR (Configurable Fault Status Register) ------------------- */
/* MemManage (bits 0..7) */
#define FD_CFSR_IACCVIOL    (1u << 0)
#define FD_CFSR_DACCVIOL    (1u << 1)
#define FD_CFSR_MUNSTKERR   (1u << 3)
#define FD_CFSR_MSTKERR     (1u << 4)
#define FD_CFSR_MLSPERR     (1u << 5)
#define FD_CFSR_MMARVALID   (1u << 7)
/* BusFault (bits 8..15) */
#define FD_CFSR_IBUSERR     (1u << 8)
#define FD_CFSR_PRECISERR   (1u << 9)
#define FD_CFSR_IMPRECISERR (1u << 10)
#define FD_CFSR_UNSTKERR    (1u << 11)
#define FD_CFSR_STKERR      (1u << 12)
#define FD_CFSR_LSPERR      (1u << 13)
#define FD_CFSR_BFARVALID   (1u << 15)
/* UsageFault (bits 16..31) */
#define FD_CFSR_UNDEFINSTR  (1u << 16)
#define FD_CFSR_INVSTATE    (1u << 17)
#define FD_CFSR_INVPC       (1u << 18)
#define FD_CFSR_NOCP        (1u << 19)
#define FD_CFSR_UNALIGNED   (1u << 24)
#define FD_CFSR_DIVBYZERO   (1u << 25)

/* --- SCB->HFSR ---------------------------------------------------------- */
#define FD_HFSR_VECTTBL     (1u << 1)
#define FD_HFSR_FORCED      (1u << 30)

/* --- RCC->CSR reset flags (STM32F4) -------------------------------------- */
#define FD_RCC_CSR_BORRSTF  (1u << 25)
#define FD_RCC_CSR_PINRSTF  (1u << 26)
#define FD_RCC_CSR_PORRSTF  (1u << 27)
#define FD_RCC_CSR_SFTRSTF  (1u << 28)
#define FD_RCC_CSR_IWDGRSTF (1u << 29)
#define FD_RCC_CSR_WWDGRSTF (1u << 30)
#define FD_RCC_CSR_LPWRRSTF (1u << 31)

typedef enum {
    RESET_UNKNOWN = 0,
    RESET_POWER_ON,
    RESET_BROWN_OUT,
    RESET_PIN,          /* NRST: reset button or debugger */
    RESET_SOFTWARE,     /* NVIC_SystemReset(), e.g. after a HardFault */
    RESET_IWDG,         /* independent watchdog: main loop got stuck   */
    RESET_WWDG,
    RESET_LOW_POWER
} reset_cause_t;

/** Decode RCC_CSR. Several flags can be set at once (a power-on also sets
 *  PIN and BOR), so the most specific cause wins. */
reset_cause_t reset_cause_from_csr(uint32_t csr);
const char   *reset_cause_str(reset_cause_t cause);

/**
 * Write the names of all set CFSR/HFSR bits, separated by spaces, e.g.
 * "FORCED PRECISERR BFARVALID". Returns the number of characters written
 * (excluding NUL), always NUL-terminated if len > 0.
 */
size_t fault_describe(uint32_t cfsr, uint32_t hfsr, char *buf, size_t len);

/** True if the stacked PC is unreliable (imprecise bus fault): the CPU had
 *  already moved on when the buffered write failed. */
bool fault_pc_is_imprecise(uint32_t cfsr);

#endif /* APP_FAULT_DECODE_H */

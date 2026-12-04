/**
 * @file    diag.c
 * @brief   Reset-cause, HardFault post-mortem, watchdog, DWT timing and
 *          fault injection. Only uses CMSIS registers + a few HAL macros.
 *
 * CubeMX note: untick "Generate IRQ handler" for "Hard fault interrupt"
 * (Pinout & Configuration > System Core > NVIC > Code generation), because
 * HardFault_Handler is defined here.
 */
#include "app/diag.h"
#include <stddef.h>
#include <stdio.h>
#include <string.h>

/* ------------------------------------------------------------ backup SRAM
 * The 4 KB backup SRAM survives a system reset (and power-off with VBAT),
 * so the HardFault handler can leave a note for the next boot without any
 * linker-script changes. On a cold power-up it contains random bytes, which
 * is why every record carries a magic number and a checksum. */
#define DIAG_MAGIC 0xFA017C0Du

typedef struct {
    uint32_t     magic;
    uint32_t     boot_count;
    uint32_t     fault_valid;
    diag_fault_t fault;
    uint32_t     check;
} diag_bkp_t;

#define DIAG_BKP ((volatile diag_bkp_t *)BKPSRAM_BASE)

/* Unmapped address in the SRAM region (RAM ends at 0x2001FFFF) */
#define DIAG_INVALID_ADDR 0x20100000u

volatile bool g_diag_uart_no_rearm;

static reset_cause_t s_reset_cause;
static uint32_t      s_reset_csr;
static uint32_t      s_cycles_per_us;

static uint32_t bkp_checksum(void)
{
    const volatile uint32_t *w = (const volatile uint32_t *)DIAG_BKP;
    uint32_t n = (uint32_t)(offsetof(diag_bkp_t, check) / sizeof(uint32_t));
    uint32_t x = 0x5A5A5A5Au;
    for (uint32_t i = 0; i < n; i++) {
        x = (x << 1 | x >> 31) ^ w[i];
    }
    return x;
}

static void bkp_seal(void)
{
    DIAG_BKP->magic = DIAG_MAGIC;
    DIAG_BKP->check = bkp_checksum();
}

static bool bkp_valid(void)
{
    return DIAG_BKP->magic == DIAG_MAGIC && DIAG_BKP->check == bkp_checksum();
}

/* ------------------------------------------------------------------- init */
void diag_init(void)
{
    /* 1) Why did we reset? Read, then clear the sticky flags. */
    s_reset_csr   = RCC->CSR;
    s_reset_cause = reset_cause_from_csr(s_reset_csr);
    RCC->CSR |= RCC_CSR_RMVF;

    /* 2) DWT cycle counter for microsecond timing. */
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    s_cycles_per_us = SystemCoreClock / 1000000u;

    /* 3) Backup SRAM: PWR clock, backup-domain write access, BKPSRAM clock. */
    __HAL_RCC_PWR_CLK_ENABLE();
    HAL_PWR_EnableBkUpAccess();
    __HAL_RCC_BKPSRAM_CLK_ENABLE();
    if (!bkp_valid() || s_reset_cause == RESET_POWER_ON || s_reset_cause == RESET_BROWN_OUT) {
        DIAG_BKP->boot_count  = 0;
        DIAG_BKP->fault_valid = 0;
    }
    DIAG_BKP->boot_count++;
    bkp_seal();

    /* 4) Trap integer division by zero instead of silently returning 0. */
    SCB->CCR |= SCB_CCR_DIV_0_TRP_Msk;

    /* 5) Stop the watchdog counting while the debugger halts the core. */
    DBGMCU->APB1FZ |= DBGMCU_APB1_FZ_DBG_IWDG_STOP;
}

reset_cause_t diag_reset_cause(void) { return s_reset_cause; }
uint32_t      diag_boot_count(void)  { return DIAG_BKP->boot_count; }

bool diag_last_fault(diag_fault_t *out)
{
    if (!bkp_valid() || DIAG_BKP->fault_valid == 0u) {
        return false;
    }
    memcpy(out, (const void *)&DIAG_BKP->fault, sizeof *out);
    return true;
}

void diag_clear_fault(void)
{
    DIAG_BKP->fault_valid = 0;
    bkp_seal();
}

void diag_print_fault(const diag_fault_t *f)
{
    char bits[160];
    (void)fault_describe(f->cfsr, f->hfsr, bits, sizeof bits);
    printf("  CFSR=0x%08lX HFSR=0x%08lX -> %s\r\n",
           (unsigned long)f->cfsr, (unsigned long)f->hfsr, bits);
    printf("  PC=0x%08lX LR=0x%08lX xPSR=0x%08lX EXC_RETURN=0x%08lX\r\n",
           (unsigned long)f->pc, (unsigned long)f->lr,
           (unsigned long)f->xpsr, (unsigned long)f->exc_return);
    printf("  R0=0x%08lX R1=0x%08lX R2=0x%08lX R3=0x%08lX R12=0x%08lX\r\n",
           (unsigned long)f->r0, (unsigned long)f->r1, (unsigned long)f->r2,
           (unsigned long)f->r3, (unsigned long)f->r12);
    if (f->cfsr & FD_CFSR_BFARVALID) {
        printf("  BFAR=0x%08lX (address that caused the bus fault)\r\n", (unsigned long)f->bfar);
    }
    if (f->cfsr & FD_CFSR_MMARVALID) {
        printf("  MMFAR=0x%08lX\r\n", (unsigned long)f->mmfar);
    }
    if (fault_pc_is_imprecise(f->cfsr)) {
        printf("  note: IMPRECISE - PC is *after* the faulting store. Set\r\n"
               "        SCnSCB->ACTLR DISDEFWBUF to make bus faults precise.\r\n");
    }
    printf("  find the line: arm-none-eabi-addr2line -e firmware.elf 0x%08lX\r\n",
           (unsigned long)f->pc);
}

/* -------------------------------------------------------------- HardFault
 * Naked entry: no prologue, so SP still points at the hardware-stacked
 * frame. Bit 2 of EXC_RETURN (in LR) tells us MSP or PSP was in use. */
void diag_hardfault_c(const uint32_t *frame, uint32_t exc_return) __attribute__((used));

__attribute__((naked)) void HardFault_Handler(void)
{
    __asm volatile(
        "tst   lr, #4          \n"
        "ite   eq              \n"
        "mrseq r0, msp         \n"
        "mrsne r0, psp         \n"
        "mov   r1, lr          \n"
        "b     diag_hardfault_c\n");
}

void diag_hardfault_c(const uint32_t *frame, uint32_t exc_return)
{
    volatile diag_fault_t *f = &DIAG_BKP->fault;
    f->r0   = frame[0];
    f->r1   = frame[1];
    f->r2   = frame[2];
    f->r3   = frame[3];
    f->r12  = frame[4];
    f->lr   = frame[5];
    f->pc   = frame[6];
    f->xpsr = frame[7];
    f->exc_return = exc_return;
    f->cfsr  = SCB->CFSR;
    f->hfsr  = SCB->HFSR;
    f->mmfar = SCB->MMFAR;
    f->bfar  = SCB->BFAR;
    DIAG_BKP->fault_valid = 1;
    bkp_seal();

    /* With a debugger attached, stop right here so GDB shows the state. */
    if (CoreDebug->DHCSR & CoreDebug_DHCSR_C_DEBUGEN_Msk) {
        __BKPT(0);
    }
    NVIC_SystemReset();
}

/* -------------------------------------------------------------- watchdog
 * IWDG runs from the ~32 kHz LSI (datasheet: 17..47 kHz, so keep margin).
 * Prescaler /64 -> one count every 2 ms, reload max 4095 -> up to 8 s. */
void diag_wdt_start(uint32_t timeout_ms)
{
    uint32_t reload = timeout_ms / 2u;
    if (reload > 0x0FFFu) {
        reload = 0x0FFFu;
    }
    IWDG->KR  = 0xCCCCu;          /* start (also enables LSI)          */
    IWDG->KR  = 0x5555u;          /* unlock PR and RLR                 */
    IWDG->PR  = 4u;               /* /64                               */
    IWDG->RLR = reload;
    while (IWDG->SR != 0u) { }    /* wait until the values are latched */
    IWDG->KR  = 0xAAAAu;          /* reload                            */
}

void diag_wdt_kick(void)
{
    IWDG->KR = 0xAAAAu;
}

/* ----------------------------------------------------------------- timing */
uint32_t diag_cycles_to_us(uint32_t cycles)
{
    return (s_cycles_per_us != 0u) ? cycles / s_cycles_per_us : 0u;
}

void diag_delay_us(uint32_t us)
{
    uint32_t start = DWT->CYCCNT;
    uint32_t wait  = us * s_cycles_per_us;
    while ((DWT->CYCCNT - start) < wait) { }
}

/* ------------------------------------------------------- fault injection */
static void inject_uart(void)
{
    g_diag_uart_no_rearm = true;
    printf("UART re-arm DISABLED. Type a few characters in the next second\r\n"
           "(interrupts are off, so the 2nd byte causes an overrun)...\r\n");
    HAL_Delay(20); /* let the message leave the UART first */
    __disable_irq();
    diag_delay_us(1000000u);
    __enable_irq();
    printf("If you typed, the console is now deaf. Press B1 to recover.\r\n");
}

bool diag_inject(const char *what)
{
    if (strcmp(what, "busread") == 0) {
        printf("reading 0x%08lX ...\r\n", (unsigned long)DIAG_INVALID_ADDR);
        HAL_Delay(20);
        volatile uint32_t v = *(volatile uint32_t *)DIAG_INVALID_ADDR;
        (void)v;
    } else if (strcmp(what, "buswrite") == 0) {
        printf("writing 0x%08lX ...\r\n", (unsigned long)DIAG_INVALID_ADDR);
        HAL_Delay(20);
        *(volatile uint32_t *)DIAG_INVALID_ADDR = 0xDEADBEEFu;
    } else if (strcmp(what, "div0") == 0) {
        volatile int32_t num = 42;
        volatile int32_t den = 0;
        printf("dividing by zero ...\r\n");
        HAL_Delay(20);
        /* cppcheck-suppress zerodiv ; intentional, this is the injected fault */
        volatile int32_t q = num / den;
        (void)q;
    } else if (strcmp(what, "undef") == 0) {
        printf("executing UDF ...\r\n");
        HAL_Delay(20);
        __asm volatile(".hword 0xDE00"); /* permanently undefined Thumb opcode */
    } else if (strcmp(what, "hang") == 0) {
        printf("main loop hangs now; IWDG resets in ~%lu ms\r\n",
               (unsigned long)DIAG_WDT_TIMEOUT_MS);
        for (;;) { }
    } else if (strcmp(what, "uart") == 0) {
        inject_uart();
    } else {
        return false;
    }
    return true;
}

void diag_print_inject_help(void)
{
    printf("fault <name>: busread | buswrite | div0 | undef | hang | uart\r\n");
}

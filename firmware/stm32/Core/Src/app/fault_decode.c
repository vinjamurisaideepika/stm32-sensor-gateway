/**
 * @file    fault_decode.c
 * @brief   Human-readable fault and reset-cause decoding.
 */
#include "app/fault_decode.h"

typedef struct {
    uint32_t    mask;
    const char *name;
} bit_name_t;

static const bit_name_t k_hfsr_bits[] = {
    { FD_HFSR_VECTTBL, "VECTTBL" },
    { FD_HFSR_FORCED,  "FORCED" },
};

static const bit_name_t k_cfsr_bits[] = {
    { FD_CFSR_IACCVIOL,    "IACCVIOL" },
    { FD_CFSR_DACCVIOL,    "DACCVIOL" },
    { FD_CFSR_MUNSTKERR,   "MUNSTKERR" },
    { FD_CFSR_MSTKERR,     "MSTKERR" },
    { FD_CFSR_MLSPERR,     "MLSPERR" },
    { FD_CFSR_MMARVALID,   "MMARVALID" },
    { FD_CFSR_IBUSERR,     "IBUSERR" },
    { FD_CFSR_PRECISERR,   "PRECISERR" },
    { FD_CFSR_IMPRECISERR, "IMPRECISERR" },
    { FD_CFSR_UNSTKERR,    "UNSTKERR" },
    { FD_CFSR_STKERR,      "STKERR" },
    { FD_CFSR_LSPERR,      "LSPERR" },
    { FD_CFSR_BFARVALID,   "BFARVALID" },
    { FD_CFSR_UNDEFINSTR,  "UNDEFINSTR" },
    { FD_CFSR_INVSTATE,    "INVSTATE" },
    { FD_CFSR_INVPC,       "INVPC" },
    { FD_CFSR_NOCP,        "NOCP" },
    { FD_CFSR_UNALIGNED,   "UNALIGNED" },
    { FD_CFSR_DIVBYZERO,   "DIVBYZERO" },
};

reset_cause_t reset_cause_from_csr(uint32_t csr)
{
    /* Order matters: watchdog and software resets also pulse NRST
     * internally, and a power-on reset sets POR, BOR and PIN together. */
    if (csr & FD_RCC_CSR_IWDGRSTF) return RESET_IWDG;
    if (csr & FD_RCC_CSR_WWDGRSTF) return RESET_WWDG;
    if (csr & FD_RCC_CSR_LPWRRSTF) return RESET_LOW_POWER;
    if (csr & FD_RCC_CSR_SFTRSTF)  return RESET_SOFTWARE;
    if (csr & FD_RCC_CSR_PORRSTF)  return RESET_POWER_ON;
    if (csr & FD_RCC_CSR_BORRSTF)  return RESET_BROWN_OUT;
    if (csr & FD_RCC_CSR_PINRSTF)  return RESET_PIN;
    return RESET_UNKNOWN;
}

const char *reset_cause_str(reset_cause_t cause)
{
    switch (cause) {
    case RESET_POWER_ON:  return "power-on";
    case RESET_BROWN_OUT: return "brown-out";
    case RESET_PIN:       return "reset pin";
    case RESET_SOFTWARE:  return "software";
    case RESET_IWDG:      return "independent watchdog";
    case RESET_WWDG:      return "window watchdog";
    case RESET_LOW_POWER: return "low-power";
    default:              return "unknown";
    }
}

static size_t append(char *buf, size_t len, size_t pos, const char *s)
{
    if (pos > 0u && pos + 1u < len) {
        buf[pos++] = ' ';
    }
    while (*s != '\0' && pos + 1u < len) {
        buf[pos++] = *s++;
    }
    if (len > 0u) {
        buf[pos] = '\0';
    }
    return pos;
}

size_t fault_describe(uint32_t cfsr, uint32_t hfsr, char *buf, size_t len)
{
    size_t pos = 0;
    if (len > 0u) {
        buf[0] = '\0';
    }
    for (size_t i = 0; i < sizeof k_hfsr_bits / sizeof k_hfsr_bits[0]; i++) {
        if (hfsr & k_hfsr_bits[i].mask) {
            pos = append(buf, len, pos, k_hfsr_bits[i].name);
        }
    }
    for (size_t i = 0; i < sizeof k_cfsr_bits / sizeof k_cfsr_bits[0]; i++) {
        if (cfsr & k_cfsr_bits[i].mask) {
            pos = append(buf, len, pos, k_cfsr_bits[i].name);
        }
    }
    if (pos == 0u) {
        pos = append(buf, len, pos, "none");
    }
    return pos;
}

bool fault_pc_is_imprecise(uint32_t cfsr)
{
    return (cfsr & FD_CFSR_IMPRECISERR) != 0u;
}

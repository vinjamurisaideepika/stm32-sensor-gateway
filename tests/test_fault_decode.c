#include "test_framework.h"
#include "app/fault_decode.h"

static void test_reset_power_on_wins_over_pin_and_bor(void)
{
    uint32_t csr = FD_RCC_CSR_PORRSTF | FD_RCC_CSR_PINRSTF | FD_RCC_CSR_BORRSTF;
    EXPECT_EQ_INT(RESET_POWER_ON, reset_cause_from_csr(csr));
}

static void test_reset_watchdog_wins_over_pin(void)
{
    /* IWDG reset also drives NRST, so PINRSTF is set too. */
    uint32_t csr = FD_RCC_CSR_IWDGRSTF | FD_RCC_CSR_PINRSTF;
    EXPECT_EQ_INT(RESET_IWDG, reset_cause_from_csr(csr));
    EXPECT_EQ_STR("independent watchdog", reset_cause_str(RESET_IWDG));
}

static void test_reset_software_and_pin(void)
{
    EXPECT_EQ_INT(RESET_SOFTWARE, reset_cause_from_csr(FD_RCC_CSR_SFTRSTF | FD_RCC_CSR_PINRSTF));
    EXPECT_EQ_INT(RESET_PIN, reset_cause_from_csr(FD_RCC_CSR_PINRSTF));
    EXPECT_EQ_INT(RESET_UNKNOWN, reset_cause_from_csr(0));
}

static void test_describe_precise_bus_fault(void)
{
    char buf[128];
    fault_describe(FD_CFSR_PRECISERR | FD_CFSR_BFARVALID, FD_HFSR_FORCED, buf, sizeof buf);
    EXPECT_EQ_STR("FORCED PRECISERR BFARVALID", buf);
    EXPECT_FALSE(fault_pc_is_imprecise(FD_CFSR_PRECISERR));
}

static void test_describe_imprecise(void)
{
    char buf[128];
    fault_describe(FD_CFSR_IMPRECISERR, FD_HFSR_FORCED, buf, sizeof buf);
    EXPECT_EQ_STR("FORCED IMPRECISERR", buf);
    EXPECT_TRUE(fault_pc_is_imprecise(FD_CFSR_IMPRECISERR));
}

static void test_describe_usage_faults(void)
{
    char buf[128];
    fault_describe(FD_CFSR_DIVBYZERO, 0, buf, sizeof buf);
    EXPECT_EQ_STR("DIVBYZERO", buf);
    fault_describe(FD_CFSR_UNDEFINSTR | FD_CFSR_INVSTATE, 0, buf, sizeof buf);
    EXPECT_EQ_STR("UNDEFINSTR INVSTATE", buf);
}

static void test_describe_none_and_truncation(void)
{
    char buf[128];
    char small[8];
    fault_describe(0, 0, buf, sizeof buf);
    EXPECT_EQ_STR("none", buf);
    fault_describe(FD_CFSR_IMPRECISERR, FD_HFSR_FORCED, small, sizeof small);
    EXPECT_EQ_STR("FORCED ", small); /* cut, but terminated and in bounds */
}

void suite_fault_decode(void)
{
    printf("fault_decode\n");
    RUN_TEST(test_reset_power_on_wins_over_pin_and_bor);
    RUN_TEST(test_reset_watchdog_wins_over_pin);
    RUN_TEST(test_reset_software_and_pin);
    RUN_TEST(test_describe_precise_bus_fault);
    RUN_TEST(test_describe_imprecise);
    RUN_TEST(test_describe_usage_faults);
    RUN_TEST(test_describe_none_and_truncation);
}

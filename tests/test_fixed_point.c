#include "test_framework.h"
#include "app/fixed_point.h"
#include <stdint.h>

static const char *fmt(int32_t v)
{
    static char buf[32];
    fp_format_centi(buf, sizeof buf, v);
    return buf;
}

static void test_format_basic(void)
{
    EXPECT_EQ_STR("25.34", fmt(2534));
    EXPECT_EQ_STR("0.00", fmt(0));
    EXPECT_EQ_STR("0.05", fmt(5));
    EXPECT_EQ_STR("1.00", fmt(100));
}

/* The classic bug: -5 / 100 == 0 in C, so naive code prints "0.05"
 * instead of "-0.05" and loses the sign of small negative values. */
static void test_format_small_negative_keeps_sign(void)
{
    EXPECT_EQ_STR("-0.05", fmt(-5));
    EXPECT_EQ_STR("-4.05", fmt(-405));
}

static void test_format_extremes(void)
{
    EXPECT_EQ_STR("21474836.47", fmt(INT32_MAX));
    EXPECT_EQ_STR("-21474836.48", fmt(INT32_MIN));
}

static void test_format_truncates_safely(void)
{
    char buf[4] = { 'x', 'x', 'x', 'x' };
    size_t n = fp_format_centi(buf, sizeof buf, 2534);
    EXPECT_EQ_INT(5, n);           /* needed length, like snprintf */
    EXPECT_EQ_STR("25.", buf);     /* NUL-terminated, never overflows */
}

static void test_parse_valid(void)
{
    int32_t v;
    EXPECT_TRUE(fp_parse_centi("23", &v));    EXPECT_EQ_INT(2300, v);
    EXPECT_TRUE(fp_parse_centi("23.5", &v));  EXPECT_EQ_INT(2350, v);
    EXPECT_TRUE(fp_parse_centi("-4.25", &v)); EXPECT_EQ_INT(-425, v);
    EXPECT_TRUE(fp_parse_centi("+7", &v));    EXPECT_EQ_INT(700, v);
    EXPECT_TRUE(fp_parse_centi(".5", &v));    EXPECT_EQ_INT(50, v);
}

static void test_parse_rejects_garbage(void)
{
    int32_t v = 1234;
    EXPECT_FALSE(fp_parse_centi("", &v));
    EXPECT_FALSE(fp_parse_centi("-", &v));
    EXPECT_FALSE(fp_parse_centi("abc", &v));
    EXPECT_FALSE(fp_parse_centi("22.5C", &v));
    EXPECT_FALSE(fp_parse_centi("1.234", &v));
    EXPECT_FALSE(fp_parse_centi("999999999", &v)); /* would overflow int32 */
    EXPECT_FALSE(fp_parse_centi(NULL, &v));
    EXPECT_EQ_INT(1234, v); /* output untouched on error */
}

static void test_roundtrip(void)
{
    for (int32_t x = -12000; x <= 12000; x += 37) {
        int32_t back;
        EXPECT_TRUE(fp_parse_centi(fmt(x), &back));
        EXPECT_EQ_INT(x, back);
    }
}

void suite_fixed_point(void)
{
    printf("fixed_point\n");
    RUN_TEST(test_format_basic);
    RUN_TEST(test_format_small_negative_keeps_sign);
    RUN_TEST(test_format_extremes);
    RUN_TEST(test_format_truncates_safely);
    RUN_TEST(test_parse_valid);
    RUN_TEST(test_parse_rejects_garbage);
    RUN_TEST(test_roundtrip);
}

/**
 * @file    test_framework.h
 * @brief   Tiny dependency-free unit test helper (a few macros, no malloc).
 *          Good enough for pure C modules; failures print file:line.
 */
#ifndef TEST_FRAMEWORK_H
#define TEST_FRAMEWORK_H

#include <stdio.h>
#include <string.h>

extern int g_tests_run, g_tests_failed, g_current_failed;

#define TEST_FAIL_(fmt, ...)                                                   \
    do {                                                                       \
        printf("    FAIL %s:%d: " fmt "\n", __FILE__, __LINE__, __VA_ARGS__);  \
        g_current_failed = 1;                                                  \
    } while (0)

#define EXPECT_TRUE(c)                                                         \
    do { if (!(c)) TEST_FAIL_("expected true: %s", #c); } while (0)

#define EXPECT_FALSE(c)                                                        \
    do { if (c) TEST_FAIL_("expected false: %s", #c); } while (0)

#define EXPECT_EQ_INT(exp, act)                                                \
    do {                                                                       \
        long long e_ = (long long)(exp), a_ = (long long)(act);                \
        if (e_ != a_) TEST_FAIL_("%s == %s: expected %lld, got %lld",          \
                                 #exp, #act, e_, a_);                          \
    } while (0)

#define EXPECT_EQ_STR(exp, act)                                                \
    do {                                                                       \
        const char *e_ = (exp), *a_ = (act);                                   \
        if (strcmp(e_, a_) != 0) TEST_FAIL_("expected \"%s\", got \"%s\"",     \
                                            e_, a_);                           \
    } while (0)

#define RUN_TEST(fn)                                                           \
    do {                                                                       \
        g_current_failed = 0;                                                  \
        fn();                                                                  \
        g_tests_run++;                                                         \
        if (g_current_failed) { g_tests_failed++; printf("  [FAIL] %s\n", #fn); } \
        else                  { printf("  [ ok ] %s\n", #fn); }                \
    } while (0)

#endif /* TEST_FRAMEWORK_H */

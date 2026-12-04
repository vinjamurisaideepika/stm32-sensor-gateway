#include "test_framework.h"
#include "app/ring_buffer.h"

static void test_empty_pop_fails(void)
{
    ring_buffer_t rb;
    uint8_t b;
    rb_init(&rb);
    EXPECT_FALSE(rb_pop(&rb, &b));
}

static void test_fifo_order(void)
{
    ring_buffer_t rb;
    uint8_t b;
    rb_init(&rb);
    for (uint8_t i = 0; i < 10; i++) EXPECT_TRUE(rb_push(&rb, i));
    for (uint8_t i = 0; i < 10; i++) {
        EXPECT_TRUE(rb_pop(&rb, &b));
        EXPECT_EQ_INT(i, b);
    }
}

/* One slot is kept free to tell "full" from "empty": capacity is SIZE-1. */
static void test_capacity_is_size_minus_one(void)
{
    ring_buffer_t rb;
    rb_init(&rb);
    for (unsigned i = 0; i < RING_BUFFER_SIZE - 1u; i++) EXPECT_TRUE(rb_push(&rb, (uint8_t)i));
    EXPECT_FALSE(rb_push(&rb, 0xEE));
}

static void test_wraparound(void)
{
    ring_buffer_t rb;
    uint8_t b;
    rb_init(&rb);
    /* Push/pop 3x the size so head and tail wrap several times. */
    for (unsigned i = 0; i < 3u * RING_BUFFER_SIZE; i++) {
        EXPECT_TRUE(rb_push(&rb, (uint8_t)i));
        EXPECT_TRUE(rb_pop(&rb, &b));
        EXPECT_EQ_INT((uint8_t)i, b);
    }
    EXPECT_FALSE(rb_pop(&rb, &b));
}

void suite_ring_buffer(void)
{
    printf("ring_buffer\n");
    RUN_TEST(test_empty_pop_fails);
    RUN_TEST(test_fifo_order);
    RUN_TEST(test_capacity_is_size_minus_one);
    RUN_TEST(test_wraparound);
}

/* Unit tests for the idle wait plan and the idle accumulator. */
#include "bbc_idle.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

static void test_plan(void)
{
    bbc_idle_plan_t p;

    p = bbc_idle_plan(1000, 1000, 300, 1, 0);
    CHECK(p.action == BBC_IDLE_DONE);
    p = bbc_idle_plan(1001, 1000, 300, 1, 0);
    CHECK(p.action == BBC_IDLE_DONE);
    p = bbc_idle_plan(900, 1000, 300, 1, 0);
    CHECK(p.action == BBC_IDLE_SPIN);
    p = bbc_idle_plan(700, 1000, 300, 1, 0);
    CHECK(p.action == BBC_IDLE_SPIN);
    p = bbc_idle_plan(699, 1000, 300, 1, 0);
    CHECK(p.action == BBC_IDLE_SLEEP && p.wake_us == 700);
}

static void test_plan_without_timer(void)
{
    bbc_idle_plan_t p;

    /* The next tick is past the spin margin: spin. */
    p = bbc_idle_plan(0, 20000, 300, 0, 25000);
    CHECK(p.action == BBC_IDLE_SPIN);
    /* A tick before the margin ends a sleep. */
    p = bbc_idle_plan(0, 20000, 300, 0, 10000);
    CHECK(p.action == BBC_IDLE_SLEEP && p.wake_us == 10000);
    /* A tick already due is no guarantee. */
    p = bbc_idle_plan(10000, 20000, 300, 0, 10000);
    CHECK(p.action == BBC_IDLE_SPIN);
}

static void test_accumulator(void)
{
    bbc_idle_t idle;

    bbc_idle_reset(&idle);
    CHECK(bbc_idle_percent(&idle, 0) == 0);
    CHECK(bbc_idle_percent(&idle, 1000) == 0);
    bbc_idle_add_sleep(&idle, 100, 400);
    bbc_idle_add_sleep(&idle, 500, 500);
    bbc_idle_add_sleep(&idle, 600, 500);
    CHECK(idle.slept_us == 300);
    CHECK(bbc_idle_percent(&idle, 1000) == 30);
    CHECK(bbc_idle_percent(&idle, 200) == 100);
    bbc_idle_reset(&idle);
    CHECK(idle.slept_us == 0);
}

static void test_counter(void)
{
    CHECK(bbc_counter_hz(54000, 1000) == 54000000u);
    CHECK(bbc_counter_hz(27000, 1000) == 27000000u);
    CHECK(bbc_counter_hz(5, 0) == 0);
    /* Agreeing within 2% keeps the nominal rate. */
    CHECK(bbc_counter_choose_hz(54500000u, 54000000u) == 54000000u);
    CHECK(bbc_counter_choose_hz(53000000u, 54000000u) == 54000000u);
    /* A counter at half the claimed rate is believed. */
    CHECK(bbc_counter_choose_hz(27000000u, 54000000u) == 27000000u);
    CHECK(bbc_counter_choose_hz(108000000u, 54000000u) == 108000000u);
    /* Nonsense measurements fall back to the nominal rate. */
    CHECK(bbc_counter_choose_hz(0, 54000000u) == 54000000u);
    CHECK(bbc_counter_choose_hz(5000, 54000000u) == 54000000u);
    CHECK(bbc_counter_choose_hz(4000000000u, 54000000u) == 54000000u);
    CHECK(bbc_counter_choose_hz(27000000u, 0) == 27000000u);
}

static void test_ticks_percent(void)
{
    CHECK(bbc_idle_ticks_percent(0, 0) == 0);
    CHECK(bbc_idle_ticks_percent(50, 100) == 50);
    CHECK(bbc_idle_ticks_percent(100, 100) == 100);
    CHECK(bbc_idle_ticks_percent(150, 100) == 100);
    CHECK(bbc_idle_ticks_percent(99, 100) == 99);
    /* A core asleep for all of 5 s on a 27 MHz counter reads 50% against a
     * 54 MHz nominal window and 100% against the measured one. */
    CHECK(bbc_idle_ticks_percent(135000000u, 5u * 54000000u) == 50);
    CHECK(bbc_idle_ticks_percent(135000000u, 5u * 27000000u) == 100);
}

static void test_history(void)
{
    bbc_history_t h;
    char text[512];

    bbc_history_init(&h);
    CHECK(bbc_history_format(&h, text, sizeof text) == 0 && text[0] == '\0');
    bbc_history_push(&h, 70);
    bbc_history_push(&h, 74);
    bbc_history_push(&h, 100000);
    CHECK(bbc_history_format(&h, text, sizeof text) == strlen(text));
    CHECK(strcmp(text, "70,74,65535") == 0);
    /* Past the capacity the oldest samples drop and the newest stays last. */
    for (unsigned i = 0; i < BBC_HISTORY_SLOTS + 5u; i++) {
        bbc_history_push(&h, i);
    }
    CHECK(h.count == BBC_HISTORY_SLOTS);
    bbc_history_format(&h, text, sizeof text);
    CHECK(strncmp(text, "5,6,7,", 6) == 0);
    CHECK(strcmp(text + strlen(text) - 3, ",64") == 0);
    {
        unsigned commas = 0;

        for (const char *c = text; *c != '\0'; c++) {
            commas += *c == ',';
        }
        CHECK(commas == BBC_HISTORY_SLOTS - 1u);
    }
    /* A short buffer cuts after a whole number. */
    CHECK(bbc_history_format(&h, text, 10) == 9 && strcmp(text, "5,6,7,8,9") == 0);
    CHECK(bbc_history_format(&h, text, 0) == 0);
}

int main(void)
{
    test_plan();
    test_plan_without_timer();
    test_accumulator();
    test_counter();
    test_ticks_percent();
    test_history();
    if (failures != 0) {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("idle tests passed\n");
    return 0;
}

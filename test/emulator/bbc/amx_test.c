#include "bbc_amx.h"

#include <stdio.h>

static int failures;

#define CHECK(cond)                                                     \
    do                                                                  \
    {                                                                   \
        if (!(cond))                                                    \
        {                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                 \
        }                                                               \
    } while (0)

static void test_idle(void)
{
    bbc_amx_t a;

    bbc_amx_init(&a);
    CHECK(bbc_amx_port_b(&a) == 0xFF);
    CHECK(bbc_amx_poll(&a, 0, 0) == 0);
    CHECK(a.cb1 == 1 && a.cb2 == 1);
}

static void test_x_pulses(void)
{
    bbc_amx_t a;
    int i;

    bbc_amx_init(&a);
    bbc_amx_move(&a, 2, 0);
    for (i = 0; i < 2; i++)
    {
        CHECK(bbc_amx_poll(&a, 0, 0) == BBC_AMX_STEP_X);
        CHECK(a.cb1 == 0 && (a.portb & BBC_AMX_PB_X) != 0);
        CHECK(bbc_amx_poll(&a, 1, 0) == BBC_AMX_STEP_X);
        CHECK(a.cb1 == 1);
    }
    CHECK(a.dx == 0);
    CHECK(bbc_amx_poll(&a, 0, 0) == 0);
    bbc_amx_move(&a, -1, 0);
    CHECK(bbc_amx_poll(&a, 0, 0) == BBC_AMX_STEP_X);
    CHECK(a.cb1 == 0 && (a.portb & BBC_AMX_PB_X) == 0);
}

static void test_y_pulses(void)
{
    bbc_amx_t a;

    bbc_amx_init(&a);
    bbc_amx_move(&a, 0, 1);
    CHECK(bbc_amx_poll(&a, 0, 0) == BBC_AMX_STEP_Y);
    CHECK(a.cb2 == 0 && (a.portb & BBC_AMX_PB_Y) == 0);
    CHECK(bbc_amx_poll(&a, 0, 0) == BBC_AMX_STEP_Y);
    bbc_amx_move(&a, 0, -1);
    CHECK(bbc_amx_poll(&a, 0, 0) == BBC_AMX_STEP_Y);
    CHECK(a.cb2 == 0 && (a.portb & BBC_AMX_PB_Y) != 0);
}

static void test_both_axes_and_pending(void)
{
    bbc_amx_t a;

    bbc_amx_init(&a);
    bbc_amx_move(&a, 1, 1);
    CHECK(bbc_amx_poll(&a, 1, 1) == 0);
    CHECK(bbc_amx_poll(&a, 1, 0) == BBC_AMX_STEP_Y);
    CHECK(a.cb1 == 1 && a.cb2 == 0 && a.dx == 1 && a.dy == 0);
    CHECK(bbc_amx_poll(&a, 0, 1) == (BBC_AMX_STEP_X | BBC_AMX_STEP_Y));
    CHECK(a.cb1 == 0 && a.cb2 == 1 && a.dx == 0);
}

static void test_buttons(void)
{
    bbc_amx_t a;

    bbc_amx_init(&a);
    bbc_amx_buttons(&a, BBC_AMX_BTN_LEFT);
    CHECK((a.portb & 0xE0) == 0xC0);
    bbc_amx_buttons(&a, BBC_AMX_BTN_MIDDLE | BBC_AMX_BTN_RIGHT);
    CHECK((a.portb & 0xE0) == 0x20);
    bbc_amx_buttons(&a, 0);
    CHECK((a.portb & 0xE0) == 0xE0);
}

static void test_clamp_and_reset(void)
{
    bbc_amx_t a;

    bbc_amx_init(&a);
    bbc_amx_move(&a, 100000, -100000);
    CHECK(a.dx == BBC_AMX_QUEUE_MAX && a.dy == -BBC_AMX_QUEUE_MAX);
    bbc_amx_buttons(&a, BBC_AMX_BTN_RIGHT);
    bbc_amx_poll(&a, 0, 0);
    CHECK(a.cb1 == 0);
    bbc_amx_reset(&a);
    CHECK(a.dx == 0 && a.dy == 0 && a.cb1 == 1 && a.cb2 == 1);
    CHECK((a.portb & 0xE0) == 0x60);
}

int main(void)
{
    test_idle();
    test_x_pulses();
    test_y_pulses();
    test_both_axes_and_pending();
    test_buttons();
    test_clamp_and_reset();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("amx_test: ok\n");
    return 0;
}

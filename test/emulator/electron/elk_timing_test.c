#include "elk_timing.h"

#include <stdio.h>

static int failures;

#define CHECK(cond)                                                            \
    do                                                                         \
    {                                                                          \
        if (!(cond))                                                           \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
            failures++;                                                        \
        }                                                                      \
    } while (0)

static void test_ram(void)
{
    /* Modes 4 to 6 never hold the CPU: 1 MHz, with one tick lost on an odd
     * 2 MHz phase. */
    for (unsigned mode = 4; mode <= 6; mode++)
    {
        CHECK(elk_cycle_ticks(mode, 10, 0, ELK_CLASS_RAM) == 2);
        CHECK(elk_cycle_ticks(mode, 10, 1, ELK_CLASS_RAM) == 3);
        CHECK(elk_cycle_ticks(mode, 10, 40, ELK_CLASS_RAM) == 2);
        CHECK(elk_cycle_ticks(mode, 300, 79, ELK_CLASS_RAM) == 3);
    }
    /* Modes 0 to 3 stall to the end of the fetch at tick 80. */
    for (unsigned mode = 0; mode <= 3; mode++)
    {
        CHECK(elk_cycle_ticks(mode, 0, 0, ELK_CLASS_RAM) == 82);
        CHECK(elk_cycle_ticks(mode, 0, 1, ELK_CLASS_RAM) == 81);
        CHECK(elk_cycle_ticks(mode, 0, 79, ELK_CLASS_RAM) == 3);
        CHECK(elk_cycle_ticks(mode, 0, 80, ELK_CLASS_RAM) == 2);
        CHECK(elk_cycle_ticks(mode, 0, 81, ELK_CLASS_RAM) == 3);
        CHECK(elk_cycle_ticks(mode, 0, 127, ELK_CLASS_RAM) == 3);
    }
    /* Past the last line with pixels the screen is not fetched. */
    CHECK(elk_cycle_ticks(0, 255, 0, ELK_CLASS_RAM) == 82);
    CHECK(elk_cycle_ticks(0, 256, 0, ELK_CLASS_RAM) == 2);
    CHECK(elk_cycle_ticks(3, 249, 0, ELK_CLASS_RAM) == 82);
    CHECK(elk_cycle_ticks(3, 250, 0, ELK_CLASS_RAM) == 2);
    CHECK(elk_cycle_ticks(3, 311, 5, ELK_CLASS_RAM) == 3);
    /* The blank lines of a mode 3 row hold the CPU off RAM too. */
    CHECK(elk_cycle_ticks(3, 8, 0, ELK_CLASS_RAM) ==
          (ELK_BLANK_LINES_CONTEND != 0 ? 82u : 2u));
}

static void test_others(void)
{
    for (unsigned mode = 0; mode < 7; mode++)
    {
        for (unsigned tick = 0; tick < 3; tick++)
        {
            CHECK(elk_cycle_ticks(mode, 5, tick, ELK_CLASS_ROM) == 1);
            CHECK(elk_cycle_ticks(mode, 5, tick, ELK_CLASS_FAST) == 1);
            CHECK(elk_cycle_ticks(mode, 5, tick, ELK_CLASS_KEYBOARD) ==
                  2 + (tick & 1));
            CHECK(elk_cycle_ticks(mode, 5, tick, ELK_CLASS_BUS) ==
                  2 + (tick & 1));
        }
    }
    CHECK(elk_cycle_ticks(0, 5, 0, ELK_CLASS_ULA) ==
          (ELK_ULA_REGISTERS_1MHZ != 0 ? 2u : 1u));
}

static void test_loop_rate(void)
{
    /* A loop of RAM accesses in mode 0 gets 48 free ticks out of 128 per
     * line, a mode 4 loop gets all of them. Walk one field of accesses. */
    unsigned long used0 = 0, used4 = 0, n0 = 0, n4 = 0;

    for (unsigned mode = 0; mode <= 4; mode += 4)
    {
        unsigned long t = 0, n = 0;

        while (t < (unsigned long)ELK_FIELD_TICKS)
        {
            unsigned line = (unsigned)(t / ELK_LINE_TICKS);
            unsigned tick = (unsigned)(t % ELK_LINE_TICKS);

            t += elk_cycle_ticks(mode, line, tick, ELK_CLASS_RAM);
            n++;
        }
        if (mode == 0)
        {
            used0 = t;
            n0 = n;
        }
        else
        {
            used4 = t;
            n4 = n;
        }
    }
    CHECK(used0 >= ELK_FIELD_TICKS && used4 >= ELK_FIELD_TICKS);
    /* Mode 4: one access per two ticks. Mode 0: 24 per line for 256 lines,
     * then 64 per line for the 56 lines left. */
    CHECK(n4 > 19900 && n4 < 20000);
    CHECK(n0 == 9728);
}

int main(void)
{
    test_ram();
    test_others();
    test_loop_rate();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("elk timing tests passed\n");
    return 0;
}

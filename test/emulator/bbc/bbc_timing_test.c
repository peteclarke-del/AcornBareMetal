#include "bbc_timing.h"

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

static void test_ranges(void)
{
    static const uint16_t slow[] = { 0xFC00, 0xFDFF, 0xFE00, 0xFE08, 0xFE1F,
                                     0xFE40, 0xFE60, 0xFE7F, 0xFEC0, 0xFEDF };
    static const uint16_t fast[] = { 0x0000, 0x7FFF, 0x8000, 0xBFFF, 0xFBFF,
                                     0xFE20, 0xFE30, 0xFE3F, 0xFE80, 0xFEA0,
                                     0xFEE0, 0xFEFF, 0xFF00, 0xFFFF };
    unsigned i;

    for (i = 0; i < sizeof(slow) / sizeof(slow[0]); i++)
    {
        CHECK(bbc_cycle_cost(slow[i], 0) == 2u);
        CHECK(bbc_cycle_cost(slow[i], 1) == 3u);
        CHECK(bbc_cycle_cost(slow[i], 1000) == 2u);
        CHECK(bbc_cycle_cost(slow[i], 1001) == 3u);
    }
    for (i = 0; i < sizeof(fast) / sizeof(fast[0]); i++)
    {
        CHECK(bbc_cycle_cost(fast[i], 0) == 1u);
        CHECK(bbc_cycle_cost(fast[i], 1) == 1u);
    }
}

/* A polling loop on a VIA register: LDA &FE4D, AND #&40, BEQ back is 9 bus
 * cycles. Only the data read of the LDA is held. The first pass starts the
 * read on an odd cycle and pays 3; every later pass starts it on an even one
 * and pays 2, so the loop settles at 10 cycles. */
static void test_loop(void)
{
    uint64_t t = 0;
    unsigned pass;

    for (pass = 0; pass < 1000; pass++)
    {
        uint64_t start = t;

        t += 3;                          /* LDA abs: opcode, lo, hi */
        t += bbc_cycle_cost(0xFE4D, t);  /* data read */
        t += 2;                          /* AND #: opcode, operand */
        t += 3;                          /* BEQ taken */
        CHECK(t - start == (pass == 0 ? 11u : 10u));
    }
    CHECK(t == 10001u);
}

int main(void)
{
    test_ranges();
    test_loop();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("bbc timing ok\n");
    return 0;
}

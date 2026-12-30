#include <stdio.h>
#include <string.h>

#include "bbc_hudclk.h"

static int failures;

#define CHECK(c)                                              \
    do                                                        \
    {                                                         \
        if (!(c))                                             \
        {                                                     \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); \
            failures++;                                       \
        }                                                     \
    } while (0)

static int says(unsigned khz, unsigned mhz, const char *want)
{
    char out[BBC_HUDCLK_MAX];
    bbc_hudclk_in_t in = {khz, mhz};

    bbc_hudclk_format(out, sizeof(out), &in);
    if (strcmp(out, want) != 0)
    {
        printf("got \"%s\", want \"%s\"\n", out, want);
        return 0;
    }
    return 1;
}

int main(void)
{
    char tiny[6];
    bbc_hudclk_in_t in = {2000, 1400};

    CHECK(says(2000, 1400, "2.00 MHz  Pi 1400"));
    CHECK(says(2000, 1000, "2.00 MHz  Pi 1000"));
    CHECK(says(4000, 1800, "4.00 MHz  Pi 1800"));
    CHECK(says(8000, 1500, "8.00 MHz  Pi 1500"));
    CHECK(says(16000, 2400, "16.00 MHz  Pi 2400"));
    CHECK(says(2000, 0, "2.00 MHz"));
    /* A governor ratio is any whole multiple. */
    CHECK(says(6000, 1800, "6.00 MHz  Pi 1800"));
    CHECK(says(1999, 1400, "2.00 MHz  Pi 1400"));
    /* Out of range values are held to the widest line. */
    CHECK(says(4000000, 99999, "99.99 MHz  Pi 9999"));
    bbc_hudclk_format(tiny, sizeof(tiny), &in);
    CHECK(strlen(tiny) == 5);
    bbc_hudclk_format(tiny, 0, &in);
    if (failures == 0)
    {
        printf("hudclk tests passed\n");
    }
    return failures != 0;
}

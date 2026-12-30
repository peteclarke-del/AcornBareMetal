#include "bbc_hudclk.h"

#include "format.h"

#define EMULATED_KHZ_MAX 99990u
#define HOST_MHZ_MAX 9999u

void bbc_hudclk_format(char *out, size_t cap, const bbc_hudclk_in_t *in)
{
    unsigned khz = in->emulated_khz;
    unsigned mhz = in->host_mhz;

    if (cap == 0)
    {
        return;
    }
    if (khz > EMULATED_KHZ_MAX)
    {
        khz = EMULATED_KHZ_MAX;
    }
    if (mhz > HOST_MHZ_MAX)
    {
        mhz = HOST_MHZ_MAX;
    }
    /* Round to the hundredth of a MHz. */
    khz = (khz + 5u) / 10u;
    if (mhz == 0)
    {
        (void)bbc_snprintf(out, cap, "%u.%02u MHz", khz / 100u, khz % 100u);
    }
    else
    {
        (void)bbc_snprintf(out, cap, "%u.%02u MHz  Pi %u", khz / 100u, khz % 100u,
                       mhz);
    }
}

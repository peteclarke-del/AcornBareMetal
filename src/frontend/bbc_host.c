#include "bbc_host.h"

#include <strings.h>

typedef struct
{
    const char *name;
    const char *key;
    unsigned mhz;
    unsigned ipc_x10;
} family_t;

/* Clock and instructions per clock for the cores of each family: A53, A53,
 * A72 and A76. The clocks are the stock ones (a Pi 4 at 1500 MHz); the firmware's own
 * figure replaces them when it is given. The Pi 3
 * and Pi 4 figures were checked against a Pi 3B+ and a Pi 4 measured on
 * 2026-12-29: the same loops, converted to instructions with these figures,
 * agree between the boards within 15%. The Zero 2 W and Pi 5 figures are
 * assumptions. */
static const family_t k_family[BBC_HOST_FAMILIES] = {
    {"unknown board", "unknown", 1000u, 8u},
    {"Zero 2 W", "zero2w", 1000u, 8u},
    {"Pi 3", "pi3", 1400u, 8u},
    {"Pi 4", "pi4", 1500u, 15u},
    {"Pi 5", "pi5", 2400u, 20u},
};

#define FIELD_MS 20u
#define LIMIT_PERCENT 85u

void bbc_host_make(bbc_host_t *host, bbc_host_family_t family,
                   unsigned arm_mhz)
{
    const family_t *f;

    if ((unsigned)family >= BBC_HOST_FAMILIES)
    {
        family = BBC_HOST_UNKNOWN;
    }
    f = &k_family[family];
    host->family = family;
    host->cores = 4u;
    host->mhz = f->mhz;
    if (arm_mhz != 0u)
    {
        /* The clock the firmware holds: a throttled board counts for less, a
         * raised Pi clock for more. A figure far above the family's is a bad
         * answer, not an overclock. */
        host->mhz = arm_mhz < f->mhz * 3u / 2u ? arm_mhz : f->mhz * 3u / 2u;
    }
    host->ipc_x10 = f->ipc_x10;
    host->budget_k = bbc_host_capacity_k(host) * LIMIT_PERCENT / 100u;
}

unsigned bbc_host_capacity_k(const bbc_host_t *host)
{
    /* MHz is millions of cycles a second, so cycles in 20 ms is mhz * 20
     * thousand; times the instructions per cycle. */
    return host->mhz * FIELD_MS * host->ipc_x10 / 10u;
}

const char *bbc_host_name(bbc_host_family_t family)
{
    return (unsigned)family < BBC_HOST_FAMILIES ? k_family[family].name
                                                : k_family[0].name;
}

const char *bbc_host_key(bbc_host_family_t family)
{
    return (unsigned)family < BBC_HOST_FAMILIES ? k_family[family].key
                                                : k_family[0].key;
}

int bbc_host_parse(const char *text, bbc_host_family_t *family)
{
    for (unsigned i = 1; i < BBC_HOST_FAMILIES; i++)
    {
        if (strcasecmp(text, k_family[i].key) == 0)
        {
            *family = (bbc_host_family_t)i;
            return 0;
        }
    }
    return -1;
}

const bbc_host_t *bbc_host_reference(void)
{
    static bbc_host_t host;

    bbc_host_make(&host, BBC_HOST_PI4, 0u);
    return &host;
}

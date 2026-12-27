#include "acorn_boot.h"

/* ADFS old-map check byte of a free space sector. */
static uint8_t map_check(const uint8_t *sector)
{
    unsigned total = 255;
    int i;

    for (i = 254; i >= 0; i--)
    {
        if (total > 255u)
        {
            total = (total & 0xFFu) + 1u;
        }
        total += sector[i];
    }
    return (uint8_t)total;
}

int acorn_boot_option(const uint8_t *data, size_t size, int adfs)
{
    if (data == NULL || size < 512u)
    {
        return -1;
    }
    if (!adfs)
    {
        return (data[256 + 6] >> 4) & 3;
    }
    if (map_check(data) != data[255] || map_check(data + 256) != data[511])
    {
        return -1; /* not an old-map disc */
    }
    return data[256 + 0xFD] & 3;
}

#define MMB_HEADER 0x2000u
#define MMB_DISC 0x32000u

int acorn_boot_mmb_option(const mmc_backing_t *mmb)
{
    uint8_t head[8];
    uint8_t sector[256];
    uint64_t at;

    if (mmb == NULL || mmb->read == NULL || mmb->size < MMB_HEADER + MMB_DISC ||
        mmb->read(mmb->ctx, 0, head, sizeof(head)) != 0)
    {
        return -1;
    }
    at = MMB_HEADER + (uint64_t)(head[0] | (head[4] << 8)) * MMB_DISC + 256u;
    if (at + sizeof(sector) > mmb->size ||
        mmb->read(mmb->ctx, at, sector, sizeof(sector)) != 0)
    {
        return -1;
    }
    return (sector[6] >> 4) & 3;
}

const char *acorn_boot_reason(int code)
{
    switch (code)
    {
    case ACORN_BOOT_NO_DISC:
        return "No disc in drive 0";
    case ACORN_BOOT_NO_OPTION:
        return "Disc has no boot option: set *OPT 4,n";
    case ACORN_BOOT_NO_FS:
        return "No filing system ROM fitted for this disc";
    default:
        return "";
    }
}

int acorn_boot_begin(acorn_boot_t *b, int shift_down, uint32_t commands)
{
    b->phase = ACORN_BOOT_HOLD;
    b->owns_shift = shift_down == 0;
    b->fields = 0;
    b->commands = commands;
    return b->owns_shift;
}

static int finish(acorn_boot_t *b)
{
    int release = b->owns_shift;

    b->phase = ACORN_BOOT_IDLE;
    b->owns_shift = 0;
    return release;
}

int acorn_boot_step(acorn_boot_t *b, uint32_t commands)
{
    if (b->phase == ACORN_BOOT_IDLE)
    {
        return 0;
    }
    b->fields++;
    if (b->phase == ACORN_BOOT_HOLD && commands != b->commands)
    {
        b->phase = ACORN_BOOT_GRACE;
        b->fields = 0;
    }
    if (b->phase == ACORN_BOOT_GRACE)
    {
        return b->fields >= ACORN_BOOT_GRACE_FIELDS ? finish(b) : 0;
    }
    return b->fields >= ACORN_BOOT_CEILING_FIELDS ? finish(b) : 0;
}

void acorn_boot_user_shift(acorn_boot_t *b)
{
    if (b->phase != ACORN_BOOT_IDLE)
    {
        b->owns_shift = 0;
    }
}

int acorn_boot_abort(acorn_boot_t *b)
{
    return b->phase != ACORN_BOOT_IDLE ? finish(b) : 0;
}

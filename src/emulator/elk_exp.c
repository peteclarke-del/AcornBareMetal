#include "elk_exp.h"

#include <string.h>

#define PLUS3_CONTROL 0xFCC0u
#define PLUS3_FDC 0xFCC4u

void elk_exp_init(elk_exp_t *e)
{
    memset(e, 0, sizeof(*e));
    wd1770_init(&e->wdc);
}

static void plus3_control(elk_exp_t *e, uint8_t value, uint64_t now)
{
    int unit = (value & 1u) != 0u ? 0 : (value & 2u) != 0u ? 1 : -1;

    e->drive_control = value;
    wd1770_select(&e->wdc, unit, (value & 4u) != 0u, (value & 8u) == 0u, now);
    if ((value & 0x20u) == 0u)
    {
        wd1770_reset(&e->wdc);
    }
}

void elk_exp_reset(elk_exp_t *e, int cold)
{
    (void)cold;
    if ((e->flags & ELK_EXP_PLUS3) != 0u)
    {
        wd1770_reset(&e->wdc);
        e->drive_control = 0;
    }
}

int elk_exp_read(elk_exp_t *e, uint16_t addr, uint64_t now, int effects,
                 uint8_t *value)
{
    if ((e->flags & ELK_EXP_PLUS3) != 0u && addr >= PLUS3_FDC &&
        addr < PLUS3_FDC + 4u)
    {
        if (effects != 0)
        {
            *value = wd1770_read(&e->wdc, addr & 3u, now);
        }
        else
        {
            *value = 0xFFu;
        }
        return 1;
    }
    return 0;
}

void elk_exp_write(elk_exp_t *e, uint16_t addr, uint8_t value, uint64_t now)
{
    if ((e->flags & ELK_EXP_PLUS3) != 0u)
    {
        if (addr == PLUS3_CONTROL)
        {
            plus3_control(e, value, now);
        }
        else if (addr >= PLUS3_FDC && addr < PLUS3_FDC + 4u)
        {
            wd1770_write(&e->wdc, addr & 3u, value, now);
        }
    }
}

int elk_exp_nmi(elk_exp_t *e, uint64_t now)
{
    if ((e->flags & ELK_EXP_PLUS3) == 0u)
    {
        return 0;
    }
    if (e->wdc.due <= now)
    {
        wd1770_run(&e->wdc, now);
    }
    return wd1770_nmi(&e->wdc);
}

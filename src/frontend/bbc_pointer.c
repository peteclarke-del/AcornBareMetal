#include "bbc_pointer.h"

static int clip(int v, int max)
{
    return v < 0 ? 0 : v >= max ? max - 1 : v;
}

static int bank(int counts)
{
    return counts > BBC_POINTER_BANK    ? BBC_POINTER_BANK
           : counts < -BBC_POINTER_BANK ? -BBC_POINTER_BANK
                                        : counts;
}

void bbc_pointer_init(bbc_pointer_t *p, int width, int height)
{
    p->width = width;
    p->height = height;
    bbc_pointer_reset(p);
}

void bbc_pointer_reset(bbc_pointer_t *p)
{
    p->have = 0;
    p->x = 0;
    p->y = 0;
    p->dx = 0;
    p->dy = 0;
    p->buttons = 0;
}

void bbc_pointer_event(bbc_pointer_t *p, unsigned buttons, int x, int y)
{
    x = clip(x, p->width);
    y = clip(y, p->height);
    if (p->have != 0)
    {
        p->dx = bank(p->dx + (x - p->x) * BBC_POINTER_SCALE);
        p->dy = bank(p->dy + (y - p->y) * BBC_POINTER_SCALE);
    }
    p->have = 1;
    p->x = x;
    p->y = y;
    p->buttons = buttons & 7u;
}

unsigned bbc_pointer_take(bbc_pointer_t *p, int *dx, int *dy)
{
    *dx = p->dx;
    *dy = p->dy;
    p->dx = 0;
    p->dy = 0;
    return p->buttons;
}

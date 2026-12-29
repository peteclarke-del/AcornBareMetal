#include "bbc_amx.h"

static int clamp_queue(int v)
{
    if (v > BBC_AMX_QUEUE_MAX)
    {
        return BBC_AMX_QUEUE_MAX;
    }
    if (v < -BBC_AMX_QUEUE_MAX)
    {
        return -BBC_AMX_QUEUE_MAX;
    }
    return v;
}

static void set_pin(bbc_amx_t *a, uint8_t bit, int level)
{
    a->portb = (uint8_t)(level != 0 ? (a->portb | bit) : (a->portb & ~bit));
}

void bbc_amx_reset(bbc_amx_t *a)
{
    a->dx = 0;
    a->dy = 0;
    a->cb1 = 1;
    a->cb2 = 1;
    a->portb = 0xFFu;
    bbc_amx_buttons(a, a->buttons);
}

void bbc_amx_init(bbc_amx_t *a)
{
    a->buttons = 0;
    bbc_amx_reset(a);
}

void bbc_amx_move(bbc_amx_t *a, int dx, int dy)
{
    a->dx = clamp_queue(a->dx + dx);
    a->dy = clamp_queue(a->dy + dy);
}

void bbc_amx_buttons(bbc_amx_t *a, uint8_t mask)
{
    a->buttons = (uint8_t)(mask & 0x07u);
    set_pin(a, 0x20u, (a->buttons & BBC_AMX_BTN_LEFT) == 0u);
    set_pin(a, 0x40u, (a->buttons & BBC_AMX_BTN_MIDDLE) == 0u);
    set_pin(a, 0x80u, (a->buttons & BBC_AMX_BTN_RIGHT) == 0u);
}

unsigned bbc_amx_poll(bbc_amx_t *a, int cb1_pending, int cb2_pending)
{
    unsigned stepped = 0;

    if (a->dx != 0 && cb1_pending == 0)
    {
        int positive = a->dx > 0;

        a->dx += positive ? -1 : 1;
        a->cb1 ^= 1u;
        set_pin(a, BBC_AMX_PB_X, positive ? a->cb1 : !a->cb1);
        stepped |= BBC_AMX_STEP_X;
    }
    if (a->dy != 0 && cb2_pending == 0)
    {
        int positive = a->dy > 0;

        a->dy += positive ? -1 : 1;
        a->cb2 ^= 1u;
        set_pin(a, BBC_AMX_PB_Y, positive ? !a->cb2 : a->cb2);
        stepped |= BBC_AMX_STEP_Y;
    }
    return stepped;
}

uint8_t bbc_amx_port_b(const bbc_amx_t *a)
{
    return a->portb;
}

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

/* One count is one low pulse on the axis clock: the direction pin is set as
 * the clock falls and held until it has risen again. */
static unsigned step_axis(int *pending, uint8_t *clock, int irq_pending,
                          uint8_t *portb, uint8_t bit, unsigned flag,
                          int positive_high)
{
    if (*clock == 0u)
    {
        *clock = 1u;
        return flag;
    }
    if (*pending == 0 || irq_pending != 0)
    {
        return 0;
    }
    *clock = 0u;
    *portb = (uint8_t)((*pending > 0) == (positive_high != 0)
                           ? (*portb | bit)
                           : (*portb & ~bit));
    *pending += *pending > 0 ? -1 : 1;
    return flag;
}

unsigned bbc_amx_poll(bbc_amx_t *a, int cb1_pending, int cb2_pending)
{
    return step_axis(&a->dx, &a->cb1, cb1_pending, &a->portb, BBC_AMX_PB_X,
                     BBC_AMX_STEP_X, 1) |
           step_axis(&a->dy, &a->cb2, cb2_pending, &a->portb, BBC_AMX_PB_Y,
                     BBC_AMX_STEP_Y, 0);
}

uint8_t bbc_amx_port_b(const bbc_amx_t *a)
{
    return a->portb;
}

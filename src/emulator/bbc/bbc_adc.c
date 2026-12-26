#include "bbc_adc.h"

#include <string.h>

/* 0..65520 across the stick's travel, 32760 at the centre. */
static uint16_t axis_value(int16_t v)
{
    int32_t r = (int32_t)(((int64_t)v * 32760) / 32768) + 32760;

    if (r < 0)
    {
        r = 0;
    }
    if (r > 0xFFFF)
    {
        r = 0xFFFF;
    }
    return (uint16_t)r;
}

void bbc_adc_init(bbc_adc_t *a)
{
    memset(a, 0, sizeof(*a));
    a->status = 0x40;
    a->done = BBC_ADC_IDLE;
    for (int i = 0; i < 4; i++)
    {
        a->chan[i] = 32760;
    }
}

void bbc_adc_set_stick(bbc_adc_t *a, int port, const joy_stick_t *s)
{
    if (port < 0 || port > 1)
    {
        return;
    }
    a->chan[port * 2] = axis_value(s->x);
    a->chan[port * 2 + 1] = axis_value(s->y);
}

uint8_t bbc_adc_read(const bbc_adc_t *a, unsigned reg)
{
    switch (reg & 3u)
    {
    case 0:
        return a->status;
    case 1:
        return a->high;
    case 2:
        return a->low;
    default:
        return 0x40;
    }
}

void bbc_adc_write(bbc_adc_t *a, unsigned reg, uint8_t value, uint64_t now)
{
    if ((reg & 3u) != 0)
    {
        return;
    }
    a->latch = value;
    a->status = (uint8_t)((value & 0x0Fu) | 0x80u);
    a->cb1 = 1;
    a->done = now + ((value & 8u) != 0 ? BBC_ADC_CYCLES_12BIT : BBC_ADC_CYCLES_8BIT);
}

void bbc_adc_run(bbc_adc_t *a, uint64_t now)
{
    if (now < a->done)
    {
        return;
    }
    uint16_t v = a->chan[a->latch & 3u];

    v &= (a->latch & 8u) != 0 ? 0xFFF0u : 0xFF00u;
    a->status = (uint8_t)((a->latch & 0x0Fu) | 0x40u | ((v & 0xC000u) >> 10));
    a->high = (uint8_t)(v >> 8);
    a->low = (uint8_t)v;
    a->cb1 = 0;
    a->done = BBC_ADC_IDLE;
}

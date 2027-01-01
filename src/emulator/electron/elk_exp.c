#include "elk_exp.h"

#include <string.h>

#define PLUS1_ADC 0xFC70u
#define PLUS1_PRINTER 0xFC71u
#define PLUS1_STATUS 0xFC72u
/* An ADC0844 conversion takes about 80 us. */
#define ADC_TICKS 160u

#define JOY_FIRSTBYTE_LIMIT 8192

#define PLUS3_CONTROL 0xFCC0u
#define PLUS3_FDC 0xFCC4u

/* An axis in -128..127, negated as on the Plus 1's wiring. */
static int adc_axis(const elk_exp_t *e, unsigned channel)
{
    const joy_stick_t *s = &e->stick[(channel >> 1) & 1u];

    return -(((channel & 1u) != 0u ? s->y : s->x) >> 8);
}

/* The control byte picks a channel in bits 0-1 and what is subtracted from
 * it in bits 2-3: the neighbouring axis, nothing, or stick 2's Y. */
static uint8_t adc_convert(const elk_exp_t *e, uint8_t control)
{
    unsigned ch = control & 3u;
    int dat1 = adc_axis(e, ch);
    int dat2 = 0;

    switch (control & 0x0Cu)
    {
    case 0x00:
    case 0x08:
        dat2 = adc_axis(e, ch ^ 1u);
        break;
    case 0x0C:
        dat2 = adc_axis(e, 3u);
        break;
    default:
        break;
    }
    dat1 = dat1 > 127 ? 127 : dat1;
    dat2 = dat2 > 127 ? 127 : dat2;
    return (uint8_t)(dat1 - dat2 + 128);
}

/* Active low: up, down, left, right and fire, past a quarter of the travel. */
static uint8_t firstbyte_read(const elk_exp_t *e)
{
    const joy_stick_t *s = &e->stick[0];
    uint8_t v = 0xFFu;

    v &= (uint8_t)~(s->y < -JOY_FIRSTBYTE_LIMIT ? 0x01u : 0u);
    v &= (uint8_t)~(s->y >= JOY_FIRSTBYTE_LIMIT ? 0x02u : 0u);
    v &= (uint8_t)~(s->x < -JOY_FIRSTBYTE_LIMIT ? 0x04u : 0u);
    v &= (uint8_t)~(s->x >= JOY_FIRSTBYTE_LIMIT ? 0x08u : 0u);
    v &= (uint8_t)~((s->buttons & (JOY_FIRE1 | JOY_FIRE2)) != 0u ? 0x10u : 0u);
    return v;
}

void elk_exp_init(elk_exp_t *e)
{
    memset(e, 0, sizeof(*e));
    wd1770_init(&e->wdc);
    elk_ap5_init(&e->ap5);
    elk_sd_init(&e->sd);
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
    e->irq_due = 0;
    elk_ap5_reset(&e->ap5);
    if (e->bus != NULL)
    {
        bus1m_reset(e->bus, cold);
    }
    elk_sd_reset(&e->sd);
    e->adc_done = 0;
    e->adc_data = 0;
    if ((e->flags & ELK_EXP_PLUS3) != 0u)
    {
        wd1770_reset(&e->wdc);
        e->drive_control = 0;
    }
}

static int tube_window(const elk_exp_t *e, uint16_t addr)
{
    return e->tube != NULL && (e->flags & ELK_EXP_AP5) != 0u &&
           addr >= ELK_AP5_TUBE && addr < ELK_AP5_TUBE + 16u;
}

int elk_exp_read(elk_exp_t *e, uint16_t addr, uint64_t now, int effects,
                 uint8_t *value)
{
    if (e->sd.kind != ELK_SD_NONE &&
        elk_sd_read(&e->sd, addr, now, effects, value) != 0)
    {
        return 1;
    }
    if ((e->flags & ELK_EXP_PLUS1) != 0u || e->sd.kind == ELK_SD_128)
    {
        int plus1 = (e->flags & ELK_EXP_PLUS1) != 0u;

        if (addr == PLUS1_ADC)
        {
            *value = e->adc_data;
            return 1;
        }
        if (addr == PLUS1_STATUS)
        {
            *value = plus1 ? (uint8_t)(0x3Fu | (now < e->adc_done ? 0x40u : 0u))
                           : 0xBFu;
            *value &= (uint8_t)~((e->stick[0].buttons & JOY_FIRE1) != 0u
                                     ? 0x10u : 0u);
            *value &= (uint8_t)~((e->stick[1].buttons & JOY_FIRE1) != 0u &&
                                         plus1 ? 0x20u : 0u);
            return 1;
        }
    }
    if (e->sd.kind == ELK_SD_128 && (e->flags & ELK_EXP_PLUS3) == 0u &&
        (addr == 0xFCC0u || addr == 0xFCD0u))
    {
        *value = (uint8_t)(0xFFu & ~((e->stick[0].buttons & JOY_FIRE1) != 0u
                                       ? 0x10u : 0u));
        return 1;
    }
    if ((e->flags & ELK_EXP_FIRSTBYTE) != 0u &&
        (e->flags & ELK_EXP_PLUS3) == 0u && addr == 0xFCC0u)
    {
        *value = firstbyte_read(e);
        return 1;
    }
    if ((e->flags & ELK_EXP_AP5) != 0u && addr >= ELK_AP5_VIA &&
        addr < ELK_AP5_VIA + 16u)
    {
        elk_ap5_run(&e->ap5, now);
        *value = elk_ap5_read(&e->ap5, addr & 15u, effects);
        e->irq_due = 0;
        return 1;
    }
    if (tube_window(e, addr))
    {
        *value = tube_host_read(e->tube, addr & 7u, now, effects);
        return 1;
    }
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
    if (e->bus != NULL && bus1m_read(e->bus, addr, now, effects, value))
    {
        e->irq_due = 0;
        return 1;
    }
    return 0;
}

void elk_exp_write(elk_exp_t *e, uint16_t addr, uint8_t value, uint64_t now)
{
    if (e->sd.kind != ELK_SD_NONE)
    {
        elk_sd_write(&e->sd, addr, value, now);
    }
    if ((e->flags & ELK_EXP_PLUS1) != 0u || e->sd.kind == ELK_SD_128)
    {
        if (addr == PLUS1_ADC)
        {
            e->adc_data = adc_convert(e, value);
            e->adc_done = now + ADC_TICKS;
        }
        else if (addr == PLUS1_PRINTER && (e->flags & ELK_EXP_PLUS1) != 0u)
        {
            if (e->printer_size < ELK_EXP_PRINTER_MAX)
            {
                e->printer[e->printer_size++] = value;
            }
            e->printer_strobes++;
        }
    }
    if ((e->flags & ELK_EXP_AP5) != 0u && addr >= ELK_AP5_VIA &&
        addr < ELK_AP5_VIA + 16u)
    {
        elk_ap5_run(&e->ap5, now);
        elk_ap5_write(&e->ap5, addr & 15u, value);
        e->irq_due = 0;
    }
    if (tube_window(e, addr))
    {
        tube_host_write(e->tube, addr & 7u, value, now);
    }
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
    if (e->bus != NULL)
    {
        (void)bus1m_write(e->bus, addr, value, now);
        e->irq_due = 0;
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
    return wd1770_intrq(&e->wdc);
}

/* Brings the AP5 and the bus devices to 'now' and works out the level they
 * hold and the cycle they next need attention. Kept out of line: a bare
 * Electron pays only the flag test in elk_exp_irq, a fitted one a compare. */
static __attribute__((noinline, cold)) void exp_irq_refresh(elk_exp_t *e,
                                                            uint64_t now)
{
    uint64_t due = UINT64_MAX;
    int level = 0;

    if (e->bus != NULL)
    {
        bus1m_run(e->bus, now);
        level = bus1m_irq(e->bus, now) != 0;
        due = bus1m_due(e->bus, now);
    }
    if ((e->flags & ELK_EXP_AP5) != 0u)
    {
        uint64_t ap5_due;

        elk_ap5_run(&e->ap5, now);
        level |= elk_ap5_irq(&e->ap5) != 0;
        ap5_due = elk_ap5_due(&e->ap5);
        due = ap5_due < due ? ap5_due : due;
    }
    e->irq_level = (uint8_t)level;
    e->irq_due = due;
}

/* The Tube's level moves with the parasite, not with the host's clock, so it
 * is looked at every tick; it is kept until the ULA says an input has moved. */
static __attribute__((noinline, cold)) void exp_tube_refresh(elk_exp_t *e,
                                                             unsigned gen)
{
    __atomic_thread_fence(__ATOMIC_ACQUIRE);
    e->tube_irq = (uint8_t)(tube_ula_host_irq(&e->tube->ula) != 0);
    e->tube_irq_gen = gen;
}

int elk_exp_irq(elk_exp_t *e, uint64_t now)
{
    unsigned gen;

    if (e->irq_live == 0u)
    {
        return 0;
    }
    if (now >= e->irq_due)
    {
        exp_irq_refresh(e, now);
    }
    if (e->irq_level != 0u)
    {
        return 1;
    }
    if ((e->flags & ELK_EXP_AP5) == 0u || e->tube == NULL)
    {
        return 0;
    }
    gen = tube_ula_line_gen(&e->tube->ula);
    if (gen != e->tube_irq_gen)
    {
        exp_tube_refresh(e, gen);
    }
    return e->tube_irq;
}

void elk_exp_refresh(elk_exp_t *e)
{
    e->irq_live = e->bus != NULL || (e->flags & ELK_EXP_AP5) != 0u;
    e->irq_due = 0;
}

#include "elk_ap5.h"

#include <string.h>

/* The shift register and wire handling follow the BBC user VIA model in
 * bbc_machine.c. */

static int sr_mode(const elk_ap5_t *a)
{
    return (a->acr >> 2) & 7;
}

/* CB1 is an output while the shift register runs on an internal clock. */
static int cb1_driven(const elk_ap5_t *a)
{
    int mode = sr_mode(a);

    return mode == 1 || mode == 2 || (mode >= 4 && mode <= 6);
}

/* The clock wire joins CB1 and PB1. A card socket holds it high; with no
 * card an undriven wire reads high too. */
static int clk_level(const elk_ap5_t *a)
{
    if (cb1_driven(a) != 0)
    {
        return a->cb1_out;
    }
    if ((a->ddrb & 0x02u) != 0u)
    {
        return (a->orb >> 1) & 1;
    }
    return 1;
}

static int cb2_level(const elk_ap5_t *a)
{
    return sr_mode(a) >= 4 ? a->cb2_out : a->cb2_ext;
}

static uint8_t pb_levels(const elk_ap5_t *a)
{
    return (uint8_t)((a->orb & a->ddrb) | (uint8_t)~a->ddrb);
}

static void set_cb2(elk_ap5_t *a, int level);

/* Pass changed levels to the card; its MISO goes back to CB2. */
static void notify(elk_ap5_t *a)
{
    uint8_t pb = pb_levels(a);
    uint8_t clk = (uint8_t)clk_level(a);
    uint8_t cb2 = (uint8_t)cb2_level(a);

    if (pb == a->seen_pb && clk == a->seen_clk && cb2 == a->seen_cb2)
    {
        return;
    }
    a->seen_pb = pb;
    a->seen_clk = clk;
    a->seen_cb2 = cb2;
    if (a->card_attached != 0)
    {
        int miso = sdcard_clock(&a->card, clk, pb & 1u);

        if (miso != a->cb2_ext)
        {
            set_cb2(a, miso);
        }
    }
}

static void set_cb2(elk_ap5_t *a, int level)
{
    int old = a->cb2_ext;
    unsigned mode = (unsigned)((a->pcr >> 5) & 7u);

    a->cb2_ext = (uint8_t)level;
    if (old != level && level == 0 && (mode == 0u || mode == 2u || mode == 4u))
    {
        a->ifr |= 0x08u;
    }
    notify(a);
}

static void sr_in(elk_ap5_t *a, int bit)
{
    a->sr = (uint8_t)((a->sr << 1) | (bit != 0 ? 1u : 0u));
}

static void sr_out(elk_ap5_t *a)
{
    a->cb2_out = (uint8_t)(a->sr >> 7);
    a->sr = (uint8_t)((a->sr << 1) | a->cb2_out);
}

static void sr_bit_done(elk_ap5_t *a)
{
    if (a->sr_count == 0u)
    {
        return;
    }
    a->sr_count--;
    if (a->sr_count == 0u)
    {
        a->ifr |= 0x04u;
        if (sr_mode(a) == 4)
        {
            a->sr_count = 8u;
        }
        else
        {
            a->sr_run = 0;
        }
    }
}

/* A change of the clock wire clocks the shift register in the external
 * clock modes. */
static void wire_update(elk_ap5_t *a)
{
    uint8_t clk = (uint8_t)clk_level(a);
    int rising;
    int mode;

    notify(a);
    if (clk == a->clk_seen)
    {
        return;
    }
    a->clk_seen = clk;
    rising = clk != 0u;
    if (cb1_driven(a) == 0 && rising == ((a->pcr & 0x10u) != 0u))
    {
        a->ifr |= 0x10u;
    }
    mode = sr_mode(a);
    if (mode == 0 && rising)
    {
        sr_in(a, cb2_level(a));
    }
    else if (mode == 3 && rising && a->sr_count != 0u)
    {
        sr_in(a, cb2_level(a));
        sr_bit_done(a);
    }
    else if (mode == 7 && !rising && a->sr_count != 0u)
    {
        sr_out(a);
        sr_bit_done(a);
    }
    notify(a);
}

static void sr_start(elk_ap5_t *a)
{
    int mode = sr_mode(a);

    a->ifr &= (uint8_t)~0x04u;
    if (mode == 0 || (mode == 4 && a->sr_run != 0u))
    {
        return;
    }
    a->sr_count = 8u;
    if (cb1_driven(a) != 0)
    {
        a->sr_run = 1u;
        a->sr_half = (mode == 2 || mode == 6)
                         ? 1u
                         : (uint16_t)((a->t2_latch & 0xFFu) + 2u);
        a->sr_div = 1u;
    }
}

static void sr_tick(elk_ap5_t *a)
{
    int mode;

    if (a->sr_run == 0u || --a->sr_div != 0u)
    {
        return;
    }
    a->sr_div = a->sr_half;
    mode = sr_mode(a);
    if (a->cb1_out != 0u)
    {
        a->cb1_out = 0;
        if (mode >= 4)
        {
            sr_out(a);
        }
        wire_update(a);
    }
    else
    {
        a->cb1_out = 1u;
        wire_update(a);
        if (mode < 4)
        {
            sr_in(a, cb2_level(a));
        }
        sr_bit_done(a);
    }
}

static void via_tick(elk_ap5_t *a)
{
    sr_tick(a);
    if (a->t1_running != 0)
    {
        if (a->t1_counter > 0u)
        {
            a->t1_counter--;
        }
        if (a->t1_counter == 0u)
        {
            a->ifr |= 0x40u;
            if ((a->acr & 0x40u) != 0u)
            {
                a->t1_counter = a->t1_latch;
            }
            else
            {
                a->t1_running = 0;
            }
        }
    }
    if ((a->acr & 0x20u) == 0u)
    {
        a->t2_counter--;
        if (a->t2_counter == 0u && a->t2_running != 0)
        {
            a->ifr |= 0x20u;
            a->t2_running = 0;
        }
    }
}

void elk_ap5_init(elk_ap5_t *a)
{
    memset(a, 0, sizeof(*a));
    elk_ap5_reset(a);
}

void elk_ap5_reset(elk_ap5_t *a)
{
    a->orb = a->ora = a->ddrb = a->ddra = a->acr = a->pcr = 0;
    a->ifr = a->ier = 0;
    a->t1_running = a->t2_running = 0;
    a->t1_latch = a->t1_counter = a->t2_latch = a->t2_counter = 0xFFFFu;
    a->sr = a->sr_count = a->sr_run = 0;
    a->cb1_out = 1u;
    a->cb2_out = 0;
    a->cb2_ext = a->card_attached != 0 ? (uint8_t)sdcard_miso(&a->card) : 0u;
    a->clk_seen = (uint8_t)clk_level(a);
    a->seen_pb = pb_levels(a);
    a->seen_clk = a->clk_seen;
    a->seen_cb2 = (uint8_t)cb2_level(a);
    if (a->card_attached != 0)
    {
        sdcard_reset(&a->card);
    }
}

void elk_ap5_run(elk_ap5_t *a, uint64_t now)
{
    if (now < a->now)
    {
        a->now = now;
    }
    while (a->now + 2u <= now)
    {
        a->now += 2u;
        via_tick(a);
    }
}

int elk_ap5_irq(const elk_ap5_t *a)
{
    return (a->ifr & a->ier & 0x7Fu) != 0u;
}

uint8_t elk_ap5_read(elk_ap5_t *a, unsigned reg, int effects)
{
    uint8_t value = 0xFFu;

    switch (reg & 0xFu)
    {
    case 0x0:
        value = (uint8_t)((a->orb & a->ddrb) |
                          ((uint8_t)(0xFDu | (uint8_t)(clk_level(a) << 1)) &
                           (uint8_t)~a->ddrb));
        if (effects != 0)
        {
            a->ifr &= (uint8_t)~0x18u;
        }
        break;
    case 0x1:
    case 0xF:
        value = (uint8_t)((a->ora & a->ddra) | (uint8_t)~a->ddra);
        if (effects != 0 && (reg & 0xFu) == 1u)
        {
            a->ifr &= (uint8_t)~0x03u;
        }
        break;
    case 0x2: value = a->ddrb; break;
    case 0x3: value = a->ddra; break;
    case 0x4:
        value = (uint8_t)(a->t1_counter & 0xFFu);
        if (effects != 0)
        {
            a->ifr &= (uint8_t)~0x40u;
        }
        break;
    case 0x5: value = (uint8_t)(a->t1_counter >> 8); break;
    case 0x6: value = (uint8_t)(a->t1_latch & 0xFFu); break;
    case 0x7: value = (uint8_t)(a->t1_latch >> 8); break;
    case 0x8:
        value = (uint8_t)(a->t2_counter & 0xFFu);
        if (effects != 0)
        {
            a->ifr &= (uint8_t)~0x20u;
        }
        break;
    case 0x9: value = (uint8_t)(a->t2_counter >> 8); break;
    case 0xA:
        value = a->sr;
        if (effects != 0)
        {
            sr_start(a);
        }
        break;
    case 0xB: value = a->acr; break;
    case 0xC: value = a->pcr; break;
    case 0xD:
        value = (uint8_t)(a->ifr & 0x7Fu);
        if (elk_ap5_irq(a) != 0)
        {
            value |= 0x80u;
        }
        break;
    case 0xE: value = (uint8_t)(a->ier | 0x80u); break;
    default: break;
    }
    return value;
}

void elk_ap5_write(elk_ap5_t *a, unsigned reg, uint8_t value)
{
    switch (reg & 0xFu)
    {
    case 0x0:
        a->orb = value;
        a->ifr &= (uint8_t)~0x18u;
        wire_update(a);
        break;
    case 0x1:
        a->ifr &= (uint8_t)~0x03u;
        a->ora = value;
        break;
    case 0xF: a->ora = value; break;
    case 0x2:
        a->ddrb = value;
        wire_update(a);
        break;
    case 0x3: a->ddra = value; break;
    case 0x4:
        a->t1_latch = (uint16_t)((a->t1_latch & 0xFF00u) | value);
        a->ifr &= (uint8_t)~0x40u;
        break;
    case 0x5:
        a->t1_latch = (uint16_t)((a->t1_latch & 0x00FFu) |
                                 ((uint16_t)value << 8));
        a->t1_counter = a->t1_latch;
        a->t1_running = 1;
        a->ifr &= (uint8_t)~0x40u;
        break;
    case 0x6:
        a->t1_latch = (uint16_t)((a->t1_latch & 0xFF00u) | value);
        break;
    case 0x7:
        a->t1_latch = (uint16_t)((a->t1_latch & 0x00FFu) |
                                 ((uint16_t)value << 8));
        break;
    case 0x8:
        a->t2_latch = (uint16_t)((a->t2_latch & 0xFF00u) | value);
        a->ifr &= (uint8_t)~0x20u;
        break;
    case 0x9:
        a->t2_latch = (uint16_t)((a->t2_latch & 0x00FFu) |
                                 ((uint16_t)value << 8));
        a->t2_counter = a->t2_latch;
        a->t2_running = 1;
        a->ifr &= (uint8_t)~0x20u;
        break;
    case 0xA:
        a->sr = value;
        sr_start(a);
        break;
    case 0xB:
        if ((a->acr & 0x40u) != 0u && (value & 0x40u) == 0u)
        {
            a->t1_running = 0;
        }
        if (((a->acr ^ value) & 0x1Cu) != 0u)
        {
            a->sr_run = 0;
            a->sr_count = 0;
            a->cb1_out = 1u;
        }
        a->acr = value;
        wire_update(a);
        break;
    case 0xC: a->pcr = value; break;
    case 0xD: a->ifr &= (uint8_t)~value; break;
    case 0xE:
        if ((value & 0x80u) != 0u)
        {
            a->ier |= (uint8_t)(value & 0x7Fu);
        }
        else
        {
            a->ier &= (uint8_t)~(value & 0x7Fu);
        }
        break;
    default: break;
    }
}

int elk_ap5_attach_card(elk_ap5_t *a, const mmc_backing_t *backing,
                        int writable)
{
    sdcard_dev_t dev;

    if (mmc_volume_init(&a->vol, backing) != 0)
    {
        return -1;
    }
    mmc_volume_device(&a->vol, &dev);
    dev.write_protect = writable == 0;
    sdcard_init(&a->card, &dev);
    a->card_attached = 1;
    a->cb2_ext = (uint8_t)sdcard_miso(&a->card);
    a->clk_seen = (uint8_t)clk_level(a);
    notify(a);
    return 0;
}

void elk_ap5_detach_card(elk_ap5_t *a)
{
    a->card_attached = 0;
    a->cb2_ext = 0;
}

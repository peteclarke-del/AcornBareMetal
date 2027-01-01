#include "via6522.h"

#include <stddef.h>

void via6522_reset(via6522_t *v)
{
    v->orb = v->ora = v->ddrb = v->ddra = v->acr = v->pcr = 0;
    v->ifr = v->ier = 0;
    v->t1_running = v->t2_running = v->t1_reload = 0;
    v->pb7_out = 1u;
    v->pb6_in = 1u;
    v->t1_latch = v->t1_counter = v->t2_latch = v->t2_counter = 0xFFFFu;
    v->sr = v->sr_count = v->sr_run = 0;
    v->sr_div = v->sr_half = 0;
    v->cb1_out = 1u;
    v->cb2_out = 0;
}

int via6522_sr_mode(const via6522_t *v)
{
    return (v->acr >> 2) & 7;
}

int via6522_cb1_driven(const via6522_t *v)
{
    int mode = via6522_sr_mode(v);

    return mode == 1 || mode == 2 || (mode >= 4 && mode <= 6);
}

int via6522_cb1_level(const via6522_t *v)
{
    if (via6522_cb1_driven(v) != 0)
    {
        return v->cb1_out;
    }
    if (v->pb1_is_clock != 0 && (v->ddrb & 0x02u) != 0u)
    {
        return (v->orb >> 1) & 1;
    }
    return v->cb1_ext;
}

int via6522_cb2_level(const via6522_t *v)
{
    if (via6522_sr_mode(v) >= 4)
    {
        return v->cb2_out;
    }
    return (v->pcr & 0x80u) != 0u ? v->cb2_pcr_out : v->cb2_ext;
}

int via6522_ca2_level(const via6522_t *v)
{
    return (v->pcr & 0x08u) != 0u ? v->ca2_out : v->ca2_in;
}

static void notify(via6522_t *v)
{
    if (v->wires != NULL)
    {
        v->wires(v->wires_ctx);
    }
}

static uint8_t port_pins(const via6522_t *v, int port_b)
{
    if (v->pins != NULL)
    {
        return v->pins(v->pins_ctx, port_b);
    }
    return port_b != 0 ? v->orb : v->ora;
}

/* PCR bits for an input line: 0 and 1 flag the falling edge, 2 and 3 the
 * rising edge (R6522 datasheet, PCR); 4 to 7 make the line an output. */
static int input_edge(unsigned mode, int level)
{
    return mode < 4u && (level != 0) == (mode >= 2u);
}

void via6522_set_ca1(via6522_t *v, int level)
{
    int old = v->ca1_in;

    v->ca1_in = (uint8_t)(level != 0);
    if (old != v->ca1_in && (v->ca1_in != 0u) == ((v->pcr & 0x01u) != 0u))
    {
        v->ifr |= 0x02u;
        if ((v->pcr & 0x0Eu) == 0x08u)
        {
            v->ca2_out = 1u; /* handshake output ends on the CA1 edge */
        }
        if ((v->acr & 0x01u) != 0u)
        {
            v->ira_latch = port_pins(v, 0);
        }
    }
}

void via6522_set_ca2(via6522_t *v, int level)
{
    int old = v->ca2_in;

    v->ca2_in = (uint8_t)(level != 0);
    if (old != v->ca2_in && input_edge((unsigned)((v->pcr >> 1) & 7u), level))
    {
        v->ifr |= 0x01u;
    }
}

uint8_t via6522_port_a_latched(const via6522_t *v, uint8_t value)
{
    return (v->acr & 0x01u) != 0u ? v->ira_latch : value;
}

uint8_t via6522_port_b_latched(const via6522_t *v, uint8_t value)
{
    return (v->acr & 0x02u) != 0u
               ? (uint8_t)((value & v->ddrb) | (v->irb_latch & ~v->ddrb))
               : value;
}

void via6522_port_a_access(via6522_t *v, int handshake)
{
    v->ifr &= (uint8_t)~0x02u;
    if ((v->pcr & 0x0Au) != 0x02u)
    {
        v->ifr &= (uint8_t)~0x01u;
    }
    if (handshake != 0 && (v->pcr & 0x0Cu) == 0x08u)
    {
        v->ca2_out = 0;
        v->pulse |= (v->pcr & 0x02u) != 0u ? 1u : 0u;
    }
}

void via6522_port_b_access(via6522_t *v, int is_write)
{
    v->ifr &= (uint8_t)~0x10u;
    if ((v->pcr & 0xA0u) != 0x20u)
    {
        v->ifr &= (uint8_t)~0x08u;
    }
    if (is_write != 0 && (v->pcr & 0xC0u) == 0x80u)
    {
        v->cb2_pcr_out = 0;
        v->pulse |= (v->pcr & 0x20u) != 0u ? 2u : 0u;
        notify(v);
    }
}

void via6522_pulse_end(via6522_t *v)
{
    if ((v->pulse & 1u) != 0u)
    {
        v->ca2_out = 1u;
    }
    if ((v->pulse & 2u) != 0u)
    {
        v->cb2_pcr_out = 1u;
    }
    v->pulse = 0;
    notify(v);
}

void via6522_set_cb2(via6522_t *v, int level)
{
    int old = v->cb2_ext;

    v->cb2_ext = (uint8_t)level;
    if (old != level && input_edge((unsigned)((v->pcr >> 5) & 7u), level))
    {
        v->ifr |= 0x08u;
    }
    notify(v);
}

void via6522_set_pb6(via6522_t *v, int level)
{
    int old = v->pb6_in;

    v->pb6_in = (uint8_t)(level != 0);
    if (old != 0 && level == 0 && (v->acr & 0x20u) != 0u)
    {
        v->t2_counter--;
        if (v->t2_counter == 0xFFFFu && v->t2_running != 0)
        {
            v->ifr |= 0x20u;
            v->t2_running = 0;
        }
    }
}

void via6522_set_cb1(via6522_t *v, int level)
{
    v->cb1_ext = (uint8_t)(level != 0);
    via6522_wire_update(v);
}

static void sr_in(via6522_t *v, int bit)
{
    v->sr = (uint8_t)((v->sr << 1) | (bit != 0 ? 1u : 0u));
}

static void sr_out(via6522_t *v)
{
    v->cb2_out = (uint8_t)(v->sr >> 7);
    v->sr = (uint8_t)((v->sr << 1) | v->cb2_out);
}

/* One bit done; after the eighth the flag is set and the clock stops,
 * except in free-run mode. */
static void sr_bit_done(via6522_t *v)
{
    if (v->sr_count == 0u)
    {
        return;
    }
    v->sr_count--;
    if (v->sr_count == 0u)
    {
        v->ifr |= 0x04u;
        if (via6522_sr_mode(v) == 4)
        {
            v->sr_count = 8u;
        }
        else
        {
            v->sr_run = 0;
        }
    }
}

/* A change of the CB1 wire flags the CB1 interrupt when an outside source
 * moved it and clocks the shift register in the external-clock modes. */
void via6522_wire_update(via6522_t *v)
{
    uint8_t clk = (uint8_t)via6522_cb1_level(v);
    int rising;
    int mode;

    notify(v);
    if (clk == v->clk_seen)
    {
        return;
    }
    v->clk_seen = clk;
    rising = clk != 0u;
    if (via6522_cb1_driven(v) == 0 && rising == ((v->pcr & 0x10u) != 0u))
    {
        v->ifr |= 0x10u;
        if ((v->pcr & 0xE0u) == 0x80u)
        {
            v->cb2_pcr_out = 1u;
        }
        if ((v->acr & 0x02u) != 0u)
        {
            v->irb_latch = port_pins(v, 1);
        }
    }
    mode = via6522_sr_mode(v);
    if (mode == 0 && rising)
    {
        sr_in(v, via6522_cb2_level(v));
    }
    else if (mode == 3 && rising && v->sr_count != 0u)
    {
        sr_in(v, via6522_cb2_level(v));
        sr_bit_done(v);
    }
    else if (mode == 7 && !rising && v->sr_count != 0u)
    {
        sr_out(v);
        sr_bit_done(v);
    }
    notify(v);
}

/* A read or write of SR starts a group of eight shifts. */
static void sr_start(via6522_t *v)
{
    int mode = via6522_sr_mode(v);

    v->ifr &= (uint8_t)~0x04u;
    if (mode == 0 || (mode == 4 && v->sr_run != 0u))
    {
        return;
    }
    v->sr_count = 8u;
    if (via6522_cb1_driven(v) != 0)
    {
        v->sr_run = 1u;
        v->sr_half = (mode == 2 || mode == 6)
                         ? 1u
                         : (uint16_t)((v->t2_latch & 0xFFu) + 2u);
        v->sr_div = 1u;
    }
}

void via6522_sr_tick(via6522_t *v)
{
    int mode;

    if (--v->sr_div != 0u)
    {
        return;
    }
    v->sr_div = v->sr_half;
    mode = via6522_sr_mode(v);
    if (v->cb1_out != 0u)
    {
        v->cb1_out = 0;
        if (mode >= 4)
        {
            sr_out(v);
        }
        via6522_wire_update(v);
    }
    else
    {
        v->cb1_out = 1u;
        via6522_wire_update(v);
        if (mode < 4)
        {
            sr_in(v, via6522_cb2_level(v));
        }
        sr_bit_done(v);
    }
}

uint8_t via6522_read(via6522_t *v, unsigned reg, int effects)
{
    uint8_t value = 0xFFu;

    switch (reg & 0xFu)
    {
    case 0x2: value = v->ddrb; break;
    case 0x3: value = v->ddra; break;
    case 0x4:
        value = (uint8_t)(v->t1_counter & 0xFFu);
        if (effects != 0)
        {
            v->ifr &= (uint8_t)~0x40u;
        }
        break;
    case 0x5: value = (uint8_t)(v->t1_counter >> 8); break;
    case 0x6: value = (uint8_t)(v->t1_latch & 0xFFu); break;
    case 0x7: value = (uint8_t)(v->t1_latch >> 8); break;
    case 0x8:
        value = (uint8_t)(v->t2_counter & 0xFFu);
        if (effects != 0)
        {
            v->ifr &= (uint8_t)~0x20u;
        }
        break;
    case 0x9: value = (uint8_t)(v->t2_counter >> 8); break;
    case 0xA:
        value = v->sr;
        if (effects != 0)
        {
            sr_start(v);
        }
        break;
    case 0xB: value = v->acr; break;
    case 0xC: value = v->pcr; break;
    case 0xD:
        value = (uint8_t)(v->ifr & 0x7Fu);
        if (via6522_irq(v) != 0)
        {
            value |= 0x80u;
        }
        break;
    case 0xE: value = (uint8_t)(v->ier | 0x80u); break;
    default: break;
    }
    return value;
}

void via6522_write(via6522_t *v, unsigned reg, uint8_t value)
{
    switch (reg & 0xFu)
    {
    case 0x2:
        v->ddrb = value;
        via6522_wire_update(v);
        break;
    case 0x3: v->ddra = value; break;
    case 0x4:
        v->t1_latch = (uint16_t)((v->t1_latch & 0xFF00u) | value);
        break;
    case 0x5:
        v->t1_latch = (uint16_t)((v->t1_latch & 0x00FFu) |
                                 ((uint16_t)value << 8));
        v->t1_counter = v->t1_latch;
        v->t1_running = 1;
        v->t1_reload = 0;
        v->pb7_out = 0;
        v->ifr &= (uint8_t)~0x40u;
        break;
    case 0x6:
        v->t1_latch = (uint16_t)((v->t1_latch & 0xFF00u) | value);
        break;
    case 0x7:
        v->t1_latch = (uint16_t)((v->t1_latch & 0x00FFu) |
                                 ((uint16_t)value << 8));
        v->ifr &= (uint8_t)~0x40u;
        break;
    case 0x8:
        v->t2_latch = (uint16_t)((v->t2_latch & 0xFF00u) | value);
        v->ifr &= (uint8_t)~0x20u;
        break;
    case 0x9:
        v->t2_latch = (uint16_t)((v->t2_latch & 0x00FFu) |
                                 ((uint16_t)value << 8));
        v->t2_counter = v->t2_latch;
        v->t2_running = 1;
        v->ifr &= (uint8_t)~0x20u;
        break;
    case 0xA:
        v->sr = value;
        sr_start(v);
        break;
    case 0xB:
        if ((v->acr & 0x40u) != 0u && (value & 0x40u) == 0u)
        {
            v->t1_running = 0;
            v->t1_reload = 0;
        }
        if (((v->acr ^ value) & 0x1Cu) != 0u)
        {
            v->sr_run = 0;
            v->sr_count = 0;
            v->cb1_out = 1u;
        }
        v->acr = value;
        via6522_wire_update(v);
        break;
    case 0xC:
        v->pcr = value;
        /* Manual modes drive CA2 and CB2 low or high; the handshake and
         * pulse modes idle high. */
        v->ca2_out = (uint8_t)((value & 0x0Cu) != 0x0Cu || (value & 0x02u) != 0u);
        v->cb2_pcr_out = (uint8_t)((value & 0xC0u) != 0xC0u || (value & 0x20u) != 0u);
        notify(v);
        break;
    case 0xD: v->ifr &= (uint8_t)~value; break;
    case 0xE:
        if ((value & 0x80u) != 0u)
        {
            v->ier |= (uint8_t)(value & 0x7Fu);
        }
        else
        {
            v->ier &= (uint8_t)~(value & 0x7Fu);
        }
        break;
    default: break;
    }
}

void via6522_run_to(via6522_t *v, uint64_t cycle)
{
    while (v->now < cycle)
    {
        uint64_t left = cycle - v->now;
        uint32_t q = via6522_quiet(v);

        if (q >= left)
        {
            /* Nothing but counting in the span: closed form. */
            v->t1_counter = (uint16_t)(v->t1_counter - left);
            if ((v->acr & 0x20u) == 0u)
            {
                v->t2_counter = (uint16_t)(v->t2_counter - left);
            }
            v->now = cycle;
            return;
        }
        if (q != 0u)
        {
            v->t1_counter = (uint16_t)(v->t1_counter - q);
            if ((v->acr & 0x20u) == 0u)
            {
                v->t2_counter = (uint16_t)(v->t2_counter - q);
            }
            v->now += q;
        }
        /* Counted first: a wire callback inside the tick may run the VIA
         * to the same cycle, and must find it there. */
        v->now++;
        via6522_tick(v);
    }
}

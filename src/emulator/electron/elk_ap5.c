#include "elk_ap5.h"

#include <string.h>

static uint8_t pb_levels(const elk_ap5_t *a)
{
    return (uint8_t)((a->via.orb & a->via.ddrb) | (uint8_t)~a->via.ddrb);
}

/* Pass changed levels to the card; its MISO goes back to CB2. */
static void wires(void *ctx)
{
    elk_ap5_t *a = (elk_ap5_t *)ctx;
    uint8_t pb = pb_levels(a);
    uint8_t clk = (uint8_t)via6522_cb1_level(&a->via);
    uint8_t cb2 = (uint8_t)via6522_cb2_level(&a->via);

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

        if (miso != a->via.cb2_ext)
        {
            via6522_set_cb2(&a->via, miso);
        }
    }
}

void elk_ap5_init(elk_ap5_t *a)
{
    memset(a, 0, sizeof(*a));
    /* The clock wire joins CB1 and PB1. A card socket holds it high; with
     * no card an undriven wire reads high too. */
    a->via.pb1_is_clock = 1;
    a->via.cb1_ext = 1;
    a->via.wires = wires;
    a->via.wires_ctx = a;
    elk_ap5_reset(a);
}

void elk_ap5_reset(elk_ap5_t *a)
{
    via6522_reset(&a->via);
    a->via.cb2_ext = a->card_attached != 0 ? (uint8_t)sdcard_miso(&a->card) : 0u;
    a->via.clk_seen = (uint8_t)via6522_cb1_level(&a->via);
    a->seen_pb = pb_levels(a);
    a->seen_clk = a->via.clk_seen;
    a->seen_cb2 = (uint8_t)via6522_cb2_level(&a->via);
    if (a->card_attached != 0)
    {
        sdcard_reset(&a->card);
    }
}

void elk_ap5_run(elk_ap5_t *a, uint64_t now)
{
    uint64_t via_now = now >> 1;

    /* The machine's clock moved back (reset, state load): follow it. */
    if (via_now < a->via.now)
    {
        a->via.now = via_now;
    }
    via6522_run_to(&a->via, via_now);
}

uint64_t elk_ap5_due(const elk_ap5_t *a)
{
    uint64_t d = via6522_due(&a->via);

    return d == UINT64_MAX ? UINT64_MAX : d << 1;
}

int elk_ap5_irq(const elk_ap5_t *a)
{
    return via6522_irq(&a->via);
}

uint8_t elk_ap5_read(elk_ap5_t *a, unsigned reg, int effects)
{
    via6522_t *v = &a->via;

    switch (reg & 0xFu)
    {
    case 0x0:
    {
        uint8_t value = (uint8_t)(
            (v->orb & v->ddrb) |
            ((uint8_t)(0xFDu | (uint8_t)(via6522_cb1_level(v) << 1)) &
             (uint8_t)~v->ddrb));

        if (effects != 0)
        {
            via6522_port_b_access(v, 0);
        }
        return value;
    }
    case 0x1:
    case 0xF:
        if (effects != 0 && (reg & 0xFu) == 1u)
        {
            via6522_port_a_access(v, 1);
        }
        return (uint8_t)((v->ora & v->ddra) | (uint8_t)~v->ddra);
    default:
        return via6522_read(v, reg, effects);
    }
}

void elk_ap5_write(elk_ap5_t *a, unsigned reg, uint8_t value)
{
    via6522_t *v = &a->via;

    switch (reg & 0xFu)
    {
    case 0x0:
        v->orb = value;
        via6522_port_b_access(v, 1);
        via6522_wire_update(v);
        break;
    case 0x1:
        via6522_port_a_access(v, 1);
        v->ora = value;
        break;
    case 0xF:
        v->ora = value;
        break;
    default:
        via6522_write(v, reg, value);
        break;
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
    a->via.cb2_ext = (uint8_t)sdcard_miso(&a->card);
    a->via.clk_seen = (uint8_t)via6522_cb1_level(&a->via);
    wires(a);
    return 0;
}

void elk_ap5_detach_card(elk_ap5_t *a)
{
    a->card_attached = 0;
    a->via.cb2_ext = 0;
}

#include "bbc_machine_internal.h"

/* Run the sound chip up to the current cycle; it ticks every 8 cycles. */
void bbc_sound_catch_up(bbc_machine_t *m)
{
    uint64_t ticks = (m->cycles - m->sound_cycles) / 8u;

    if (ticks != 0u)
    {
        m->sound_cycles += ticks * 8u;
        sn76489_run(&m->sound, (uint32_t)ticks);
    }
}

/* The SN76489 takes the slow data bus while latch bit 0 holds its write
 * enable low. */
void bbc_sound_bus_write(bbc_machine_t *m, const via6522_t *v)
{
    bbc_sound_catch_up(m);
    sn76489_write(&m->sound,
                  (uint8_t)((v->ora & v->ddra) | (uint8_t)~v->ddra));
}

size_t bbc_machine_take_audio(bbc_machine_t *machine, int16_t *out,
                              size_t cap)
{
    if (machine == NULL)
    {
        return 0;
    }
    bbc_sound_catch_up(machine);
    return sn76489_take(&machine->sound, out, cap);
}

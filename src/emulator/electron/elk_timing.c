#include "elk_timing.h"

#include "elk_ula.h"

static int fetch_line(unsigned mode, unsigned line)
{
    if ((mode & 4u) != 0u || line >= elk_mode_lines(mode))
    {
        return 0;
    }
    if (ELK_BLANK_LINES_CONTEND == 0 && elk_mode_row_lines(mode) == 10u)
    {
        return (line % 10u) < 8u;
    }
    return 1;
}

static unsigned one_mhz(unsigned tick)
{
    /* Wait for the next even tick, then the cycle lasts two. */
    return (tick & 1u) + 2u;
}

unsigned elk_cycle_ticks(unsigned mode, unsigned line, unsigned tick,
                         elk_class_t access)
{
    switch (access)
    {
    case ELK_CLASS_RAM:
        if (fetch_line(mode, line) != 0 && tick < ELK_FETCH_TICKS)
        {
            unsigned wait = ELK_FETCH_TICKS - tick;

            /* The fetch ends on an even tick, so no alignment is needed. */
            return wait + 2u;
        }
        return one_mhz(tick);
    case ELK_CLASS_KEYBOARD:
    case ELK_CLASS_BUS:
        return one_mhz(tick);
    case ELK_CLASS_ULA:
        return ELK_ULA_REGISTERS_1MHZ != 0 ? one_mhz(tick) : 1u;
    case ELK_CLASS_FAST:
    case ELK_CLASS_ROM:
    default:
        return 1u;
    }
}

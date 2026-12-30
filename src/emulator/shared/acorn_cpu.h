#ifndef ACORN_CPU_H
#define ACORN_CPU_H

#include <qe6502/qe6502.h>
#include "acorn_debug.h"

/* Drive the CPU's IRQ and NMI inputs from a machine's computed level. The
 * line is only touched when the level changes; last holds the level the CPU
 * last saw (-1 forces the first call through). Run every cycle, so they stay
 * inline. */

static inline void acorn_cpu_irq_level(qe6502_t *cpu, int *last, int level)
{
    if (level != *last)
    {
        DEVTRACE(DEVTRACE_VIA, DEVTRACE_IRQ, level, 0);
        qe6502_irq_assert(cpu, (uint8_t)level);
        *last = level;
    }
}

static inline void acorn_cpu_nmi_level(qe6502_t *cpu, int *last, int level)
{
    if (level != *last)
    {
        qe6502_nmi_assert(cpu, (uint8_t)level);
        *last = level;
    }
}

#endif

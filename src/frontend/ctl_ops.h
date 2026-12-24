#ifndef CTL_OPS_H
#define CTL_OPS_H

/* What the control protocol asks of the machine and the card. The firmware
 * fills it from the live loop; the host tests fill it from a scenario
 * machine. Every call runs with the machine at rest and must not block. */

#include <stddef.h>
#include <stdint.h>

typedef struct
{
    const char *machine; /* the name `machine NAME` takes, or "none" */
    const char *cpu;     /* "6502" or "65c02" */
    const char *fw;      /* firmware version text, no spaces */
    const char *caps;    /* comma separated, no spaces */
    int paused;
    uint32_t fields;
} ctl_info_t;

typedef struct ctl_ops
{
    void (*info)(void *user, ctl_info_t *out);
} ctl_ops_t;

#endif

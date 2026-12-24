#ifndef ACORN_SPACE_H
#define ACORN_SPACE_H

/* Memory spaces a debugger can read and write without going through the CPU's
 * current view. Except for ACORN_SPACE_CPU, an address is an offset into the
 * space (0 is the first byte of the RAM, shadow RAM, ANDY, HAZEL, sideways ROM
 * bank or OS ROM). A request that names a space the machine lacks, an absent
 * bank or a range that leaves the space fails with -1 and transfers nothing. */
typedef enum
{
    ACORN_SPACE_CPU,    /* what the CPU sees now, 64 KB */
    ACORN_SPACE_RAM,    /* main RAM, 32 KB; the Electron's turbo RAM is bank 1 */
    ACORN_SPACE_SHADOW, /* B+ and Master shadow screen RAM, 20 KB */
    ACORN_SPACE_ANDY,   /* B+ and Master ANDY, 4 KB */
    ACORN_SPACE_HAZEL,  /* B+ and Master HAZEL, 8 KB */
    ACORN_SPACE_ROM,    /* sideways slot 0-15, 16 KB, bank = slot */
    ACORN_SPACE_MOS,    /* operating system ROM, 16 KB */
    ACORN_SPACE_IO      /* &FC00-&FEFF read without side effects, peek only */
} acorn_space_t;

#endif

#ifndef CTL_OPS_H
#define CTL_OPS_H

/* What the control protocol asks of the machine and the card. The firmware
 * fills it from the live loop; the host tests fill it from a scenario
 * machine. Every call runs with the machine at rest and must not block.
 * Calls that can fail return 0 or a CTL_E_* number from ctl_proto.h. */

#include <stddef.h>
#include <stdint.h>

#include "acorn_debug.h"
#include "acorn_space.h"

typedef struct
{
    const char *machine; /* the name `machine NAME` takes, or "none" */
    const char *cpu;     /* "6502" or "65c02" */
    const char *fw;      /* firmware version text, no spaces */
    const char *caps;    /* comma separated, no spaces */
    int paused;
    uint32_t fields;
} ctl_info_t;

typedef struct
{
    uint16_t pc;
    uint8_t a;
    uint8_t x;
    uint8_t y;
    uint8_t s;
    uint8_t p;
    uint64_t cycles;
    int rom; /* sideways slot paged at &8000 */
} ctl_regs_t;

typedef struct
{
    uint16_t addr;
    uint16_t pc;
    uint8_t value;
} ctl_watch_hit_t;

#define CTL_WATCH_HITS 8

typedef enum
{
    CTL_RUN_RESUME,
    CTL_RUN_STEP, /* count instructions */
    CTL_RUN_OVER,
    CTL_RUN_OUT
} ctl_run_t;

typedef struct ctl_ops
{
    void (*info)(void *user, ctl_info_t *out);
    int (*regs)(void *user, ctl_regs_t *out);
    /* Write a register: A X Y S P PC. Only while stopped. */
    int (*set_reg)(void *user, int reg, uint16_t value);
    int (*peek)(void *user, acorn_space_t space, int bank, uint32_t addr,
                uint8_t *out, size_t len);
    int (*poke)(void *user, acorn_space_t space, int bank, uint32_t addr,
                const uint8_t *in, size_t len);
    /* Press or release a key by name (lower case: "a", "return", "shift"). */
    int (*key)(void *user, const char *name, int down);
    /* The Elkulator watch: replace every watch with one over addr, len bytes;
     * rom counts only writes made by code at &8000 and above. */
    int (*watch_set)(void *user, uint16_t addr, uint16_t len, int rom);
    /* The last CTL_WATCH_HITS hits, oldest first; total counts all since the
     * watch was set. Returns how many were written. */
    int (*watched)(void *user, ctl_watch_hit_t *out, uint32_t *total);
    /* Ask the machine to stop at the next instruction. The stop itself is
     * reported later, by the code that runs the machine, to the hub. */
    int (*pause)(void *user);
    /* Release a stopped machine. CTL_E_NOT_PAUSED when it is running. */
    int (*run)(void *user, ctl_run_t how, uint32_t count);
    /* Why the machine last stopped and where its registers stood. */
    int (*stop_info)(void *user, acorn_stop_t *stop, ctl_regs_t *regs);
    /* The breakpoint and watchpoint tables, or NULL without a machine. */
    acorn_debug_t *(*debug)(void *user);
    uint32_t (*now_ms)(void *user);
    /* Write the screen as a BMP to a card path. */
    int (*shot)(void *user, const char *path);
} ctl_ops_t;

#endif

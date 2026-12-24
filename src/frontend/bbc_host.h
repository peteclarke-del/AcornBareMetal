#ifndef BBC_HOST_H
#define BBC_HOST_H

/* The board the emulator runs on, as far as the options that cost emulation
 * time need to know. The Pi layer fills it once at boot; host tests may set
 * any board. A board that is not recognised counts as the weakest. */

typedef enum
{
    BBC_HOST_UNKNOWN = 0, /* treated as the Zero 2 W */
    BBC_HOST_ZERO2W,
    BBC_HOST_PI3, /* 3A+, 3B, 3B+ */
    BBC_HOST_PI4, /* 4B, 400, CM4 */
    BBC_HOST_PI5, /* 5, 500, CM5 */
    BBC_HOST_FAMILIES
} bbc_host_family_t;

typedef struct
{
    bbc_host_family_t family;
    unsigned cores;
    unsigned mhz;     /* ARM clock the budget assumes */
    unsigned ipc_x10; /* AArch64 instructions per clock, times ten */
    /* Thousands of instructions one core can run in a 20 ms field while
     * keeping 15 percent in hand. */
    unsigned budget_k;
} bbc_host_t;

/* Describe a board of this family. arm_mhz is the clock the firmware
 * reports, or 0 to use the family's own; the lower of the two is used. */
void bbc_host_make(bbc_host_t *host, bbc_host_family_t family,
                   unsigned arm_mhz);

/* Thousands of instructions one core can run in a 20 ms field. */
unsigned bbc_host_capacity_k(const bbc_host_t *host);

/* "Pi 4", "Zero 2 W" and so on; "unknown board" for BBC_HOST_UNKNOWN. */
const char *bbc_host_name(bbc_host_family_t family);

/* The key bbc_host_parse reads back: "pi4" and so on. */
const char *bbc_host_key(bbc_host_family_t family);

/* Read a family from "zero2w", "pi3", "pi4" or "pi5" (any case). Returns 0
 * on success, -1 if the text is none of them. */
int bbc_host_parse(const char *text, bbc_host_family_t *family);

/* The board host tests and the menu assume until told otherwise: a Pi 4. */
const bbc_host_t *bbc_host_reference(void);

#endif

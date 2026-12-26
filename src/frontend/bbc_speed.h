#ifndef BBC_SPEED_H
#define BBC_SPEED_H

/* Fast forward: the live loop runs several emulated fields for each field it
 * presents, so a tape load or a long computation passes sooner while the
 * display stays at 50 Hz. This is separate from the CPU overclock, which
 * changes the machine rather than how fast the host runs it. */

typedef enum
{
    BBC_FASTFWD_OFF = 0,
    BBC_FASTFWD_2X,
    BBC_FASTFWD_4X,
    BBC_FASTFWD_UNLIMITED,
    BBC_FASTFWD_COUNT
} bbc_fastfwd_t;

/* Share of the 20 ms field the live loop may spend running fields. */
#define BBC_FASTFWD_BUDGET_US 17000u

/* The most fields run for one presented field. */
#define BBC_FASTFWD_MAX_FIELDS 500u

/* How many fields to run before the next presented one. field_us is what one
 * field costs the host. A fixed rate is cut back to what fits the budget;
 * unlimited runs as many as fit. Never less than 1. */
unsigned bbc_fastfwd_fields(bbc_fastfwd_t mode, unsigned field_us);

/* "off", "2x", "4x" or "unlimited"; parse returns -1 for anything else. */
const char *bbc_fastfwd_name(bbc_fastfwd_t mode);
int bbc_fastfwd_parse(const char *text, bbc_fastfwd_t *mode);

#endif

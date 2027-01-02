#ifndef BBC_SPEED_H
#define BBC_SPEED_H

/* Fast forward: the live loop runs several emulated fields for each field it
 * presents, so a tape load or a long computation passes sooner while the
 * display stays at 50 Hz. This is separate from the CPU overclock, which
 * changes the machine rather than how fast the host runs it. */

/* CPU overclock: the 6502 runs this many ticks for each hardware cycle.
 * "max" lets the live loop pick the rate the board holds. */
typedef enum
{
    BBC_OVERCLOCK_OFF = 0,
    BBC_OVERCLOCK_2X,
    BBC_OVERCLOCK_4X,
    BBC_OVERCLOCK_8X,
    BBC_OVERCLOCK_16X,
    BBC_OVERCLOCK_32X,
    BBC_OVERCLOCK_64X,
    BBC_OVERCLOCK_MAX,
    BBC_OVERCLOCK_COUNT
} bbc_overclock_t;

/* bbc_overclock_ratio() and bbc_guard_step() read the fixed steps as powers of
 * two in enum order, 2x being 1. */
typedef char bbc_overclock_order_check[BBC_OVERCLOCK_64X == 6 ? 1 : -1];

/* The ratio a rate stands for: the fixed steps are powers of two in enum
 * order, off being 1; max is 8, the ceiling the host harness uses. */
static inline unsigned bbc_overclock_ratio(bbc_overclock_t rate)
{
    return rate == BBC_OVERCLOCK_MAX ? 8u : 1u << (unsigned)rate;
}

/* "off", "2x" up to "64x", or "max"; parse returns -1 for anything else. */
const char *bbc_overclock_name(bbc_overclock_t rate);
int bbc_overclock_parse(const char *text, bbc_overclock_t *rate);

/* The "max" overclock: the live loop times its fields and moves the ratio
 * in powers of two to keep the busiest field under BBC_MAX_TARGET_US. */
#define BBC_MAX_TARGET_US 17000u   /* 85% of a 20 ms field */
#define BBC_MAX_RAISE_US 8000u     /* raise only while under 40% */
#define BBC_MAX_WINDOW 50u         /* fields judged together */
#define BBC_MAX_HOLD_WINDOWS 10u   /* windows to wait after backing off */

typedef struct
{
    unsigned ratio;   /* in force, 2 up to the ceiling */
    unsigned fields;  /* in the window so far */
    unsigned long long busy_us;
    unsigned hold;    /* windows left before a raise is tried again */
} bbc_governor_t;

void bbc_governor_init(bbc_governor_t *g);

/* Count one field that took busy_us of the host. At the end of a window the
 * ratio may change; it never passes ceiling. Returns the ratio in force. */
unsigned bbc_governor_field(bbc_governor_t *g, unsigned busy_us,
                            unsigned ceiling);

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

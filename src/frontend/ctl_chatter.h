#ifndef CTL_CHATTER_H
#define CTL_CHATTER_H

/* Folds control connections into a few log lines. A script that opens a
 * connection per command would otherwise log two lines each; here an
 * address gets one line when it first arrives and one summary once it has
 * been quiet for a while. A small fixed table, no allocation, the clock
 * passed in. Portable C. */

#include <stdint.h>

#define CTL_CHATTER_TABLE 8
#define CTL_CHATTER_QUIET_MS 10000u

typedef struct
{
    uint32_t addr;
    uint32_t last_ms;
    uint32_t sessions;
    uint16_t active;
    uint8_t used;
} ctl_chatter_entry_t;

typedef struct
{
    ctl_chatter_entry_t e[CTL_CHATTER_TABLE];
    /* The summary of an address whose slot was reused, waiting for poll. */
    uint32_t spill_addr;
    uint32_t spill_sessions;
} ctl_chatter_t;

void ctl_chatter_init(ctl_chatter_t *t);

/* A client logged in. 1 when the address is new to the table and the
 * caller should log its arrival; 0 when it is only counted. */
int ctl_chatter_in(ctl_chatter_t *t, uint32_t addr, uint32_t now_ms);

/* A client left. */
void ctl_chatter_out(ctl_chatter_t *t, uint32_t addr, uint32_t now_ms);

/* The next address to report: one with no client left that has been quiet
 * for CTL_CHATTER_QUIET_MS, or one whose slot was reused. Returns 1 and
 * fills the address and its session count, 0 when there is none. */
int ctl_chatter_poll(ctl_chatter_t *t, uint32_t now_ms, uint32_t *addr,
                     uint32_t *sessions);

#endif

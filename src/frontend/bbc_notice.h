#ifndef BBC_NOTICE_H
#define BBC_NOTICE_H

/* Notices: the short messages about what the machine and its network and
 * card are doing. Each belongs to a kind, and each kind is set to
 * Show (a line over the picture, and in the log), Log only, or Quiet (neither).
 * Errors cannot be silenced.
 *
 * Shown notices wait in a short queue and each stays up for a few seconds. */

#include <stddef.h>
#include <stdint.h>

typedef enum
{
    BBC_NOTICE_VIEWER = 0, /* a remote display viewer connects, leaves, is replaced */
    BBC_NOTICE_CONTROL,    /* a control client connects, leaves, is refused */
    BBC_NOTICE_DISC,       /* discs, MMC and CMOS: inserted, ejected, saved */
    BBC_NOTICE_CARD,       /* settings and ROM index written, ROMs found */
    BBC_NOTICE_NETWORK,    /* link up or down, address, Wi-Fi */
    BBC_NOTICE_MENU,       /* the menu opening, closing, applying */
    BBC_NOTICE_TIMING,     /* late fields and timing restarts */
    BBC_NOTICE_INPUT,      /* keyboard attached, BREAK */
    BBC_NOTICE_MACHINE,    /* the machine running, its model, sound */
    BBC_NOTICE_ERROR,      /* something failed that the user must see */
    BBC_NOTICE_KINDS
} bbc_notice_kind_t;

typedef enum
{
    BBC_NOTICE_SHOW = 0,
    BBC_NOTICE_LOG,
    BBC_NOTICE_QUIET,
    BBC_NOTICE_LEVELS
} bbc_notice_level_t;

typedef struct
{
    uint8_t level[BBC_NOTICE_KINDS];
} bbc_notice_levels_t;

#define BBC_NOTICE_TEXT_MAX 79
#define BBC_NOTICE_QUEUE 4
#define BBC_NOTICE_SHOWN_US 4000000u

typedef struct
{
    char text[BBC_NOTICE_QUEUE][BBC_NOTICE_TEXT_MAX + 1];
    unsigned head;  /* the notice on show, or next to show */
    unsigned count; /* queued, including the one on show */
    uint64_t since; /* when the head went up; 0 if not yet */
} bbc_notice_queue_t;

/* Viewer, control, disc and network notices show; the rest go to the log
 * only. */
void bbc_notice_defaults(bbc_notice_levels_t *levels);

/* The level a kind is held to: errors always show. */
bbc_notice_level_t bbc_notice_level(const bbc_notice_levels_t *levels,
                                    bbc_notice_kind_t kind);

/* Names as written in acorn.ini: kind "viewer", level "show", "log",
 * "quiet". The parsers return -1 for a name they do not know. */
const char *bbc_notice_kind_name(bbc_notice_kind_t kind);
const char *bbc_notice_level_name(bbc_notice_level_t level);
int bbc_notice_kind_parse(const char *name);
int bbc_notice_level_parse(const char *name);

/* Set a kind's level. Errors stay on Show; returns -1 for a quiet or log-only
 * error and leaves it alone. */
int bbc_notice_set(bbc_notice_levels_t *levels, bbc_notice_kind_t kind,
                   bbc_notice_level_t level);

/* A notice has happened. Returns the level it is held to: Show queues it
 * for the screen, and the caller writes it to the log unless Quiet. */
bbc_notice_level_t bbc_notice_post(bbc_notice_queue_t *queue,
                                   const bbc_notice_levels_t *levels,
                                   bbc_notice_kind_t kind, const char *text);

/* The text to show at time now (microseconds), or NULL when nothing is
 * waiting. Moves on to the next notice once one has been up for
 * BBC_NOTICE_SHOWN_US. */
const char *bbc_notice_current(bbc_notice_queue_t *queue, uint64_t now);

#endif

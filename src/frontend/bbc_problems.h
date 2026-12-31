#ifndef BBC_PROBLEMS_H
#define BBC_PROBLEMS_H

/* Problems found while the card is read and the machine is built: what is
 * wrong, in which file and line, and what to do about it. The list is
 * filled on events only, so a clean boot costs nothing and the live loop
 * never touches it. The same text goes to the log, the screen and the
 * control port. */

#include <stddef.h>
#include <stdint.h>

typedef enum
{
    BBC_PROB_ERROR = 0, /* something does not work */
    BBC_PROB_WARN       /* works, but is probably not what was meant */
} bbc_prob_level_t;

/* Where a problem arose. A source is cleared when its step runs again. */
typedef enum
{
    BBC_PROB_SRC_CONFIG = 0, /* acorn.ini */
    BBC_PROB_SRC_BUILD,      /* the machine's ROMs and add-ons */
    BBC_PROB_SRC_MEDIA,      /* disc, MMC, tape and hard disc images */
    BBC_PROB_SRC_CARD,       /* the card itself */
    BBC_PROB_SRC_NETWORK,    /* remote display, control port, link */
    BBC_PROB_SRC_INPUT,      /* keyboard */
    BBC_PROB_SRCS
} bbc_prob_src_t;

typedef enum
{
    BBC_PROB_INI_SECTION_BAD = 0,
    BBC_PROB_INI_SECTION_UNKNOWN,
    BBC_PROB_INI_NO_EQUALS,
    BBC_PROB_INI_TOO_LONG,
    BBC_PROB_INI_KEY_UNKNOWN,
    BBC_PROB_INI_VALUE_BAD,
    BBC_PROB_INI_NO_SECTION,
    BBC_PROB_INI_EXPANSION_CLASH,
    BBC_PROB_ROM_SYSTEM_MISSING,
    BBC_PROB_ROM_SYSTEM_SIZE,
    BBC_PROB_ROM_SYSTEM_BAD,
    BBC_PROB_ROM_MISSING,
    BBC_PROB_ROM_SIZE,
    BBC_PROB_ROM_CARRIER,
    BBC_PROB_ROM_HALF,
    BBC_PROB_HD_MISSING,
    BBC_PROB_HD_BAD,
    BBC_PROB_ROM_NOT_FITTED,
    BBC_PROB_TUBE_NO_ROM,
    BBC_PROB_ADDON_NOT_FITTED,
    BBC_PROB_NO_MEMORY,
    BBC_PROB_MACHINE_NO_MEMORY,
    BBC_PROB_DISC_FAIL,
    BBC_PROB_MMB_FAIL,
    BBC_PROB_TAPE_FAIL,
    BBC_PROB_NO_KEYBOARD,
    BBC_PROB_REMOTE_NO_PASSWORD,
    BBC_PROB_CONTROL_NO_PASSWORD,
    BBC_PROB_CARD_NOT_MOUNTED,
    BBC_PROB_REMOTE_FAILED,
    BBC_PROB_CONTROL_FAILED,
    BBC_PROB_NTP_FAILED,
    BBC_PROB_PLUS3_NO_ROM,
    BBC_PROB_PLUS3_NO_DFS,
    BBC_PROB_CRASH_RECORD,
    BBC_PROB_CODES
} bbc_prob_code_t;

#define BBC_PROB_MAX 32
/* Lines of acorn.ini fill at most this many entries, so a badly broken file
 * cannot crowd out what the build finds. */
#define BBC_PROB_CONFIG_MAX 16
#define BBC_PROB_FILE_MAX 96
#define BBC_PROB_DETAIL_MAX 80

typedef struct
{
    uint8_t code;
    uint8_t level;
    uint8_t source;
    uint32_t line; /* 0 when no line applies */
    char file[BBC_PROB_FILE_MAX];
    char detail[BBC_PROB_DETAIL_MAX]; /* the key, the size found, ... */
} bbc_problem_t;

/* Add a problem of the given code; its level and source come from the code.
 * file and detail may be NULL. Returns 0, or -1 when the list is full (the
 * overflow is counted by bbc_problems_dropped). */
int bbc_problems_add(bbc_prob_code_t code, const char *file, uint32_t line,
                     const char *detail);

void bbc_problems_clear(void);
void bbc_problems_clear_source(bbc_prob_src_t source);

/* Drop the problems of one code and no others. */
void bbc_problems_clear_code(bbc_prob_code_t code);

/* Drop the problems that name this file: it has since been used or replaced. */
void bbc_problems_clear_file(const char *file);

size_t bbc_problems_count(void);
size_t bbc_problems_errors(void);

/* Whether a problem with that code is listed. */
int bbc_problems_has(bbc_prob_code_t code);
/* How many were not listed for want of room. */
size_t bbc_problems_dropped(void);

/* The line that says so: "N more problems are not listed". */
size_t bbc_problems_dropped_text(char *out, size_t cap);
const bbc_problem_t *bbc_problems_get(size_t index);

/* The short statement and the fix for a code. */
const char *bbc_problem_what(bbc_prob_code_t code);
const char *bbc_problem_fix(bbc_prob_code_t code);

/* The code's short name (such as "rom_system_missing") and its source's
 * ("config", "build", "media", "card", "network", "input"), as the control
 * port lists them. */
const char *bbc_problem_id(bbc_prob_code_t code);
const char *bbc_problem_source_name(bbc_prob_src_t source);

/* What is wrong without the place: "what: detail". */
size_t bbc_problem_text(const bbc_problem_t *problem, char *out, size_t cap);

/* One line of what is wrong: "what: detail (file, line N)". Returns its
 * length, truncated to cap - 1 bytes. */
size_t bbc_problem_summary(const bbc_problem_t *problem, char *out, size_t cap);

/* Break text at spaces into lines of at most width characters; a word
 * longer than the width is split. Calls emit for each line, with indent
 * spaces in front of every line after the first. Returns the line count. */
typedef void (*bbc_wrap_emit_fn)(void *context, const char *line);
size_t bbc_wrap(const char *text, unsigned width, unsigned indent,
                bbc_wrap_emit_fn emit, void *context);

/* The largest bbc_problems_format can produce, for sizing its buffer. */
#define BBC_PROB_FORMAT_MAX 20480

/* All problems as wrapped text for the log and the control port: per
 * problem the summary, then "Fix: ..." indented, then the dropped note.
 * Returns the length. */
size_t bbc_problems_format(char *out, size_t cap, unsigned width);

#endif

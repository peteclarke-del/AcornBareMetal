#ifndef CRASHREC_H
#define CRASHREC_H

#include <stddef.h>
#include <stdint.h>

/* The record a panic leaves on the card (CRASH.TXT): a few key lines, then
 * the tail of the log. The Pi writes it, the control port and the problems
 * list read it. */

#define CRASHREC_FILE "CRASH.TXT"
#define CRASHREC_CAUSE_MAX 96
#define CRASHREC_MAX 2048

typedef struct
{
    const char *cause; /* what the panic said, one line */
    const char *build;
    uint32_t uptime_s;
    uint32_t fields;   /* emulated fields run before it */
    const char *tail;  /* the end of the log, lines separated by \n */
} crashrec_t;

/* Writes the record, truncating the tail from its start to fit. Returns the
 * length written (never more than cap - 1). */
size_t crashrec_format(char *out, size_t cap, const crashrec_t *rec);

/* The last non-empty line of text, without its newline, as a cause. */
void crashrec_cause(const char *log, size_t len, char *out, size_t cap);

/* The value of a "key: value" line, or "" when the record lacks it. Returns 0
 * when the text is a record, -1 when it is not. */
int crashrec_get(const char *text, const char *key, char *out, size_t cap);

#endif

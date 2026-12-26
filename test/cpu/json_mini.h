/* Just enough JSON for the single-step test files: objects, arrays,
 * integers and strings without escapes beyond \" and \\. A cursor walks the
 * text; there is no tree. Errors set jp->bad and make every call return
 * quietly, so a caller checks once at the end. */
#ifndef JSON_MINI_H
#define JSON_MINI_H

#include <stddef.h>
#include <string.h>

typedef struct {
    const char *p;
    const char *end;
    int bad;
} jp_t;

static void jp_ws(jp_t *j)
{
    while (j->p < j->end &&
           (*j->p == ' ' || *j->p == '\t' || *j->p == '\n' || *j->p == '\r')) {
        j->p++;
    }
}

/* Consume c if it is next. */
static int jp_eat(jp_t *j, char c)
{
    jp_ws(j);
    if (j->p < j->end && *j->p == c) {
        j->p++;
        return 1;
    }
    return 0;
}

static void jp_need(jp_t *j, char c)
{
    if (!jp_eat(j, c)) {
        j->bad = 1;
    }
}

static long jp_int(jp_t *j)
{
    long v = 0;
    int neg = 0;

    jp_ws(j);
    if (j->p < j->end && *j->p == '-') {
        neg = 1;
        j->p++;
    }
    if (j->p >= j->end || *j->p < '0' || *j->p > '9') {
        j->bad = 1;
        return 0;
    }
    while (j->p < j->end && *j->p >= '0' && *j->p <= '9') {
        v = v * 10 + (*j->p++ - '0');
    }
    return neg ? -v : v;
}

/* Copy a string into out (at most n - 1 bytes). */
static void jp_str(jp_t *j, char *out, size_t n)
{
    size_t len = 0;

    jp_need(j, '"');
    while (!j->bad && j->p < j->end && *j->p != '"') {
        if (*j->p == '\\' && j->p + 1 < j->end) {
            j->p++;
        }
        if (len + 1 < n) {
            out[len++] = *j->p;
        }
        j->p++;
    }
    out[len] = 0;
    jp_need(j, '"');
}

/* Skip any value. */
static void jp_skip(jp_t *j)
{
    char tmp[8];

    jp_ws(j);
    if (j->p >= j->end) {
        j->bad = 1;
    } else if (*j->p == '"') {
        jp_str(j, tmp, sizeof(tmp));
    } else if (*j->p == '[' || *j->p == '{') {
        char close = *j->p == '[' ? ']' : '}';

        j->p++;
        while (!j->bad && !jp_eat(j, close)) {
            jp_skip(j);
            (void)(jp_eat(j, ',') || jp_eat(j, ':'));
        }
    } else {
        while (j->p < j->end && *j->p != ',' && *j->p != ']' && *j->p != '}') {
            j->p++;
        }
    }
}

#endif

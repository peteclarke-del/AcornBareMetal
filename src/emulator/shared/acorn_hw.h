#ifndef ACORN_HW_H
#define ACORN_HW_H

#include <stdint.h>

/* One hardware register as a named value, "group.name", for the control
 * port's hw command. */
typedef struct
{
    char name[20];
    uint16_t value;
} acorn_hw_reg_t;

#define ACORN_HW_MAX 128

/* "r7", "p15": a letter and a decimal index below 100, in buf[4]. */
static inline const char *acorn_hw_index(char *buf, char letter, unsigned i)
{
    int at = 0;

    buf[at++] = letter;
    if (i >= 10u)
    {
        buf[at++] = (char)('0' + i / 10u);
    }
    buf[at++] = (char)('0' + i % 10u);
    buf[at] = '\0';
    return buf;
}

/* Append "group.name" with a value; returns the new count. */
static inline int acorn_hw_add(acorn_hw_reg_t *out, int n, const char *group,
                               const char *name, unsigned value)
{
    char *d;

    if (n >= ACORN_HW_MAX)
    {
        return n;
    }
    d = out[n].name;
    for (; *group != '\0' && d < out[n].name + sizeof out[n].name - 2; group++)
    {
        *d++ = *group;
    }
    *d++ = '.';
    for (; *name != '\0' && d < out[n].name + sizeof out[n].name - 1; name++)
    {
        *d++ = *name;
    }
    *d = '\0';
    out[n].value = (uint16_t)value;
    return n + 1;
}

#endif

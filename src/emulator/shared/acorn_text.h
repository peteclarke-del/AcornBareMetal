#ifndef ACORN_TEXT_H
#define ACORN_TEXT_H

/* Character grid built from the bytes sent to OSWRCH, since the Electron has
 * no text screen in memory. It follows the VDU stream just far enough to keep
 * what a program printed readable: printable characters, cursor movement,
 * clear screen, TAB, scrolling and the mode change that sets the width. */

#include <stddef.h>
#include <stdint.h>

#define ACORN_TEXT_MAX_COLS 80
#define ACORN_TEXT_MAX_ROWS 32

typedef struct
{
    char grid[ACORN_TEXT_MAX_ROWS][ACORN_TEXT_MAX_COLS];
    unsigned cols;
    unsigned rows;
    unsigned x;
    unsigned y;
    unsigned wanted;      /* parameter bytes still to come for a VDU code */
    uint8_t code;
    uint8_t args[9];
    unsigned nargs;
} acorn_text_t;

void acorn_text_reset(acorn_text_t *t);

/* One byte of the VDU stream. */
void acorn_text_put(acorn_text_t *t, uint8_t byte);

/* The grid as lines separated by newlines, trailing spaces trimmed. */
void acorn_text_snapshot(const acorn_text_t *t, char *out, size_t cap);

int acorn_text_contains(const acorn_text_t *t, const char *text);

#endif

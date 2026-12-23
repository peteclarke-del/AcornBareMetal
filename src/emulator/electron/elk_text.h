#ifndef ELK_TEXT_H
#define ELK_TEXT_H

/* Character grid built from the bytes sent to OSWRCH, since the Electron has
 * no text screen in memory. It follows the VDU stream just far enough to keep
 * what a program printed readable: printable characters, cursor movement,
 * clear screen, TAB, scrolling and the mode change that sets the width. */

#include <stddef.h>
#include <stdint.h>

#define ELK_TEXT_MAX_COLS 80
#define ELK_TEXT_MAX_ROWS 32

typedef struct
{
    char grid[ELK_TEXT_MAX_ROWS][ELK_TEXT_MAX_COLS];
    unsigned cols;
    unsigned rows;
    unsigned x;
    unsigned y;
    unsigned wanted;      /* parameter bytes still to come for a VDU code */
    uint8_t code;
    uint8_t args[9];
    unsigned nargs;
} elk_text_t;

void elk_text_reset(elk_text_t *t);

/* One byte of the VDU stream. */
void elk_text_put(elk_text_t *t, uint8_t byte);

/* The grid as lines separated by newlines, trailing spaces trimmed. */
void elk_text_snapshot(const elk_text_t *t, char *out, size_t cap);

int elk_text_contains(const elk_text_t *t, const char *text);

#endif

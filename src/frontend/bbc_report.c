/* The start-up problems as a page of the menu's grid. */

#include "bbc_report.h"
#include "bbc_menu.h"
#include "bbc_problems.h"
#include "format.h"
#include <string.h>

#define BODY_TOP 2
#define BODY_ROWS (BBC_MENU_ROWS - 4)

/* The wrapped problem text, one line per row. */
static char s_page_text[8192];

static void put_row(char text[BBC_MENU_ROWS][BBC_MENU_COLS + 1],
                    uint8_t cell[BBC_MENU_ROWS][BBC_MENU_COLS], int row,
                    const char *line, size_t len, uint8_t kind)
{
    if (len > BBC_MENU_COLS)
    {
        len = BBC_MENU_COLS;
    }
    memcpy(text[row], line, len);
    memset(cell[row], kind, BBC_MENU_COLS);
}

size_t bbc_report_layout(char text[BBC_MENU_ROWS][BBC_MENU_COLS + 1],
                           uint8_t cell[BBC_MENU_ROWS][BBC_MENU_COLS],
                           const char *title, size_t page, const char *hint)
{
    const char *p = s_page_text;
    size_t lines = 0;
    size_t pages;
    size_t first;
    char head[BBC_MENU_COLS + 1];
    uint8_t kind = BBC_MENU_CELL_TEXT;

    for (int row = 0; row < BBC_MENU_ROWS; row++)
    {
        memset(text[row], ' ', BBC_MENU_COLS);
        text[row][BBC_MENU_COLS] = '\0';
    }
    memset(cell, BBC_MENU_CELL_TEXT, (size_t)BBC_MENU_ROWS * BBC_MENU_COLS);
    (void)bbc_problems_format(s_page_text, sizeof(s_page_text),
                              BBC_MENU_COLS - 2u);
    for (const char *q = s_page_text; *q != '\0'; q++)
    {
        lines += *q == '\n';
    }
    pages = lines == 0u ? 1u : (lines + BODY_ROWS - 1u) / BODY_ROWS;
    if (page >= pages)
    {
        page = pages - 1u;
    }
    if (pages > 1u)
    {
        (void)bbc_snprintf(head, sizeof(head), "%s (page %u of %u)", title,
                           (unsigned)page + 1u, (unsigned)pages);
    }
    else
    {
        (void)bbc_snprintf(head, sizeof(head), "%s", title);
    }
    put_row(text, cell, 0, head, strlen(head), BBC_MENU_CELL_TITLE);
    first = page * BODY_ROWS;
    for (size_t i = 0; i < lines; i++)
    {
        const char *end = strchr(p, '\n');

        /* A problem's lines share its colour. */
        if (strncmp(p, "Error", 5) == 0)
        {
            kind = BBC_MENU_CELL_OFF;
        }
        else if (strncmp(p, "Warning", 7) == 0)
        {
            kind = BBC_MENU_CELL_TEXT;
        }
        if (i >= first && i < first + BODY_ROWS)
        {
            put_row(text, cell, BODY_TOP + (int)(i - first), p,
                    (size_t)(end - p), kind);
        }
        p = end + 1;
    }
    put_row(text, cell, BBC_MENU_ROWS - 1, hint, strlen(hint),
            BBC_MENU_CELL_DIM);
    return pages;
}

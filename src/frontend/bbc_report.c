/* The start-up problems as a page of the menu's grid. */

#include "bbc_report.h"
#include "bbc_menu.h"
#include "bbc_problems.h"
#include "format.h"
#include <string.h>

#define BODY_TOP 2
#define BODY_ROWS (BBC_MENU_ROWS - 4)

/* The wrapped problem text, one line per row. */
static char s_page_text[BBC_PROB_FORMAT_MAX];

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

typedef struct
{
    char (*text)[BBC_MENU_COLS + 1];
    uint8_t (*cell)[BBC_MENU_COLS];
    int row;
    uint8_t kind;
    unsigned prefix; /* spaces in front of every line */
} grid_t;

static void grid_line(void *context, const char *line)
{
    grid_t *g = context;

    if (g->row < BBC_MENU_ROWS - 1)
    {
        char padded[BBC_MENU_COLS + 1];

        unsigned lead = g->prefix < BBC_MENU_COLS ? g->prefix : 0u;

        memset(padded, ' ', lead);
        (void)bbc_snprintf(padded + lead, sizeof(padded) - lead, "%s", line);
        put_row(g->text, g->cell, g->row++, padded, strlen(padded), g->kind);
    }
}

static void grid_para(grid_t *g, uint8_t kind, unsigned indent,
                      const char *text)
{
    g->kind = kind;
    g->prefix = indent;
    (void)bbc_wrap(text, BBC_MENU_COLS - 2u - indent, 0, grid_line, g);
    g->prefix = 0;
}

/* A line kept as written, for aligned columns. */
static void grid_raw(grid_t *g, uint8_t kind, unsigned indent, const char *text)
{
    g->kind = kind;
    g->prefix = indent;
    grid_line(g, text);
    g->prefix = 0;
}

static void grid_gap(grid_t *g)
{
    if (g->row < BBC_MENU_ROWS - 1)
    {
        g->row++;
    }
}

static const char k_firstrun_hint[] = "Press any key or F11 for the menu";

void bbc_report_firstrun(char text[BBC_MENU_ROWS][BBC_MENU_COLS + 1],
                         uint8_t cell[BBC_MENU_ROWS][BBC_MENU_COLS],
                         const char *machine, const char *remote)
{
    grid_t g = {text, cell, 0, BBC_MENU_CELL_TEXT, 0};
    char line[BBC_MENU_COLS * 2];

    for (int row = 0; row < BBC_MENU_ROWS; row++)
    {
        memset(text[row], ' ', BBC_MENU_COLS);
        text[row][BBC_MENU_COLS] = '\0';
    }
    memset(cell, BBC_MENU_CELL_TEXT, (size_t)BBC_MENU_ROWS * BBC_MENU_COLS);
    grid_para(&g, BBC_MENU_CELL_TITLE, 0, "First run: no system ROM");
    grid_gap(&g);
    (void)bbc_snprintf(line, sizeof(line),
                       "The card has no usable system ROM for the %s. The "
                       "ROMs are not supplied: copy your own onto the card.",
                       machine);
    grid_para(&g, BBC_MENU_CELL_TEXT, 0, line);
    grid_gap(&g);
    grid_para(&g, BBC_MENU_CELL_TEXT, 0,
              "Put them in the roms folder on the card, with the standard "
              "names below, or in the machine folders roms/BBC B, roms/BBC "
              "B+, roms/BBC Master and roms/Electron.");
    grid_gap(&g);
    grid_para(&g, BBC_MENU_CELL_ON, 0, "Expected, by machine:");
    grid_raw(&g, BBC_MENU_CELL_TEXT, 2, "BBC B       roms/OS12.ROM        16 KB");
    grid_raw(&g, BBC_MENU_CELL_TEXT, 2, "BBC B+      roms/BPOS2.ROM       32 KB");
    grid_raw(&g, BBC_MENU_CELL_TEXT, 2, "BBC Master  roms/MOS320.ROM     128 KB");
    grid_raw(&g, BBC_MENU_CELL_TEXT, 2, "Electron    roms/ELECTRON.ROM    32 KB (or 16 KB)");
    grid_gap(&g);
    grid_para(&g, BBC_MENU_CELL_ON, 0, "Found:");
    for (size_t i = 0;; i++)
    {
        const bbc_problem_t *p = bbc_problems_get(i);
        char summary[BBC_PROB_FILE_MAX + BBC_PROB_DETAIL_MAX + 160];

        if (p == NULL)
        {
            break;
        }
        if (p->code >= BBC_PROB_ROM_SYSTEM_MISSING &&
            p->code <= BBC_PROB_ROM_SYSTEM_BAD)
        {
            (void)bbc_problem_summary(p, summary, sizeof(summary));
            grid_para(&g, BBC_MENU_CELL_OFF, 2, summary);
        }
    }
    grid_gap(&g);
    if (strcmp(remote, "Off") == 0)
    {
        (void)bbc_snprintf(line, sizeof(line),
                           "With no keyboard, set remote = on in config/acorn.ini on "
                           "the card; the remote display and the control port "
                           "work without a ROM.");
    }
    else
    {
        (void)bbc_snprintf(line, sizeof(line),
                           "The remote display and the control port still work "
                           "without a ROM. Remote display: %s",
                           remote);
    }
    grid_para(&g, BBC_MENU_CELL_TEXT, 0, line);
    put_row(text, cell, BBC_MENU_ROWS - 1, k_firstrun_hint, strlen(k_firstrun_hint),
            BBC_MENU_CELL_DIM);
}

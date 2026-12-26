#include "acorn_text.h"

#include <string.h>

static const uint8_t k_vdu_params[32] = {
    0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
    0, 1, 2, 5, 0, 0, 1, 9, 8, 5, 0, 0, 4, 4, 0, 2};

static void clear(acorn_text_t *t)
{
    memset(t->grid, ' ', sizeof(t->grid));
    t->x = 0;
    t->y = 0;
}

void acorn_text_reset(acorn_text_t *t)
{
    memset(t, 0, sizeof(*t));
    t->cols = 40;
    t->rows = 25;
    clear(t);
}

static void set_mode(acorn_text_t *t, unsigned mode)
{
    static const uint8_t cols[8] = {80, 40, 20, 80, 40, 20, 40, 40};
    static const uint8_t rows[8] = {32, 32, 32, 25, 32, 32, 25, 25};

    t->cols = cols[mode & 7u];
    t->rows = rows[mode & 7u];
    clear(t);
}

static void scroll(acorn_text_t *t)
{
    memmove(t->grid[0], t->grid[1], sizeof(t->grid[0]) * (t->rows - 1u));
    memset(t->grid[t->rows - 1u], ' ', sizeof(t->grid[0]));
}

static void line_feed(acorn_text_t *t)
{
    if (t->y + 1u >= t->rows)
    {
        scroll(t);
    }
    else
    {
        t->y++;
    }
}

static void control(acorn_text_t *t)
{
    switch (t->code)
    {
    case 22:
        set_mode(t, t->args[0]);
        break;
    case 31:
        t->x = t->args[0] < t->cols ? t->args[0] : t->cols - 1u;
        t->y = t->args[1] < t->rows ? t->args[1] : t->rows - 1u;
        break;
    default:
        break;
    }
}

void acorn_text_put(acorn_text_t *t, uint8_t b)
{
    if (t->wanted != 0u)
    {
        t->args[t->nargs++] = b;
        if (--t->wanted == 0u)
        {
            control(t);
        }
        return;
    }
    if (b >= 32u && b != 127u)
    {
        t->grid[t->y][t->x] = (char)b;
        if (++t->x >= t->cols)
        {
            t->x = 0;
            line_feed(t);
        }
        return;
    }
    switch (b)
    {
    case 8:
        if (t->x > 0u)
        {
            t->x--;
        }
        break;
    case 9:
        if (t->x + 1u < t->cols)
        {
            t->x++;
        }
        break;
    case 10:
        line_feed(t);
        break;
    case 11:
        if (t->y > 0u)
        {
            t->y--;
        }
        break;
    case 12:
        clear(t);
        break;
    case 13:
        t->x = 0;
        break;
    case 30:
        t->x = 0;
        t->y = 0;
        break;
    case 127:
        if (t->x > 0u)
        {
            t->x--;
        }
        t->grid[t->y][t->x] = ' ';
        break;
    default:
        if (b < 32u && k_vdu_params[b] != 0u)
        {
            t->code = b;
            t->wanted = k_vdu_params[b];
            t->nargs = 0;
        }
        break;
    }
}

void acorn_text_snapshot(const acorn_text_t *t, char *out, size_t cap)
{
    size_t n = 0;

    if (cap == 0u)
    {
        return;
    }
    for (unsigned r = 0; r < t->rows; r++)
    {
        unsigned len = t->cols;

        while (len > 0u && t->grid[r][len - 1u] == ' ')
        {
            len--;
        }
        for (unsigned c = 0; c < len && n + 1u < cap; c++)
        {
            out[n++] = t->grid[r][c];
        }
        if (n + 1u < cap)
        {
            out[n++] = '\n';
        }
    }
    out[n] = '\0';
}

int acorn_text_contains(const acorn_text_t *t, const char *text)
{
    char snapshot[ACORN_TEXT_MAX_ROWS * (ACORN_TEXT_MAX_COLS + 1) + 1];

    acorn_text_snapshot(t, snapshot, sizeof(snapshot));
    return strstr(snapshot, text) != NULL;
}

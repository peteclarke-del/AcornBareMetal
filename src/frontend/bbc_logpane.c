#include "bbc_logpane.h"

#include <string.h>

void bbc_logpane_init(bbc_logpane_t *p)
{
    memset(p, 0, sizeof(*p));
    p->since = BBC_LOGPANE_MIN_FIELDS;
}

static void end_line(bbc_logpane_t *p)
{
    memcpy(p->line[p->head], p->cur, p->cur_len);
    p->len[p->head] = (unsigned char)p->cur_len;
    p->head = (p->head + 1u) % BBC_LOGPANE_LINES;
    if (p->count < BBC_LOGPANE_LINES)
    {
        p->count++;
    }
    p->cur_len = 0u;
    p->changed = 1;
}

void bbc_logpane_put(bbc_logpane_t *p, const char *text, size_t len)
{
    for (size_t i = 0; i < len; i++)
    {
        unsigned char c = (unsigned char)text[i];

        if (c == '\n')
        {
            end_line(p);
        }
        else if (c >= 0x20u && c < 0x7Fu && p->cur_len < BBC_LOGPANE_LINE_MAX)
        {
            p->cur[p->cur_len++] = (char)c;
        }
    }
}

int bbc_logpane_take_changed(bbc_logpane_t *p)
{
    int was = p->changed;

    p->changed = 0;
    return was;
}

int bbc_logpane_take_due(bbc_logpane_t *p)
{
    if (p->since < BBC_LOGPANE_MIN_FIELDS) {
        p->since++;
    }
    if (!p->changed || p->since < BBC_LOGPANE_MIN_FIELDS) {
        return 0;
    }
    p->changed = 0;
    p->since = 0;
    return 1;
}

void bbc_logpane_touch(bbc_logpane_t *p)
{
    p->changed = 1;
}

/* Cut a line into pieces of at most cols characters, at the last space in
 * reach where there is one. Returns the pieces; start and length of each
 * go in at and n. */
static unsigned wrap(const char *s, unsigned len, unsigned cols,
                     unsigned *at, unsigned *n)
{
    unsigned pieces = 0;
    unsigned pos = 0;

    if (len == 0u)
    {
        at[0] = 0u;
        n[0] = 0u;
        return 1u;
    }
    while (pos < len)
    {
        unsigned take = len - pos;
        unsigned skip = 0u;

        if (take > cols)
        {
            unsigned cut = cols;

            while (cut > 0u && s[pos + cut] != ' ')
            {
                cut--;
            }
            if (cut > 0u)
            {
                take = cut;
                skip = 1u;
            }
            else
            {
                take = cols;
            }
        }
        at[pieces] = pos;
        n[pieces] = take;
        pieces++;
        pos += take + skip;
    }
    return pieces;
}

unsigned bbc_logpane_view(const bbc_logpane_t *p, unsigned cols,
                          unsigned rows, bbc_logpane_row_t *out)
{
    unsigned at[BBC_LOGPANE_LINE_MAX];
    unsigned n[BBC_LOGPANE_LINE_MAX];
    unsigned filled = 0;

    if (cols == 0u || cols > BBC_LOGPANE_COLS_MAX)
    {
        return 0u;
    }
    if (rows > BBC_LOGPANE_ROWS_MAX)
    {
        rows = BBC_LOGPANE_ROWS_MAX;
    }
    /* Newest line first, its pieces last to first, into the bottom of
     * out; the rows are then moved to the top. */
    for (unsigned k = 0; k < p->count && filled < rows; k++)
    {
        unsigned idx = (p->head + BBC_LOGPANE_LINES - 1u - k) % BBC_LOGPANE_LINES;
        unsigned pieces = wrap(p->line[idx], p->len[idx], cols, at, n);

        for (unsigned j = pieces; j > 0u && filled < rows; j--)
        {
            bbc_logpane_row_t *row = &out[rows - 1u - filled];

            memcpy(*row, p->line[idx] + at[j - 1u], n[j - 1u]);
            (*row)[n[j - 1u]] = '\0';
            filled++;
        }
    }
    if (filled != 0u && filled < rows)
    {
        memmove(out, out + (rows - filled), filled * sizeof(out[0]));
    }
    return filled;
}

int bbc_logpane_fit(const bbc_layout_t *layout, unsigned cell_w,
                    unsigned cell_h, bbc_fps_rect_t *area, unsigned *cols,
                    unsigned *rows)
{
    unsigned left = layout->picture.x;
    unsigned bottom = layout->bar.h != 0u ? layout->bar.y : layout->surround.h;
    unsigned top = 0u;
    unsigned c;
    unsigned r;

    memset(area, 0, sizeof(*area));
    *cols = 0u;
    *rows = 0u;
    if (cell_w == 0u || cell_h == 0u || left <= 2u * BBC_LOGPANE_PAD)
    {
        return 0;
    }
    c = (left - 2u * BBC_LOGPANE_PAD) / cell_w;
    if (c < BBC_LOGPANE_COLS_MIN)
    {
        return 0;
    }
    if (c > BBC_LOGPANE_COLS_MAX)
    {
        c = BBC_LOGPANE_COLS_MAX;
    }
    if (layout->counter.h != 0u && !layout->counter_over_picture &&
        layout->counter.x < left)
    {
        top = layout->counter.y + layout->counter.h;
    }
    if (bottom <= top + 2u * BBC_LOGPANE_PAD)
    {
        return 0;
    }
    r = (bottom - top - 2u * BBC_LOGPANE_PAD) / cell_h;
    if (r > BBC_LOGPANE_ROWS_MAX)
    {
        r = BBC_LOGPANE_ROWS_MAX;
    }
    if (r == 0u)
    {
        return 0;
    }
    area->x = 0u;
    area->y = top;
    area->w = left;
    area->h = bottom - top;
    *cols = c;
    *rows = r;
    return 1;
}

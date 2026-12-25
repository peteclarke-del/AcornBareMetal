#include "tape_src.h"

#include "tape.h"

#include <stdlib.h>
#include <string.h>

struct tape_src
{
    uint64_t *edges;
    size_t count;
    size_t next;
};

static void set_err(char *err, size_t errcap, const char *text)
{
    if (err != NULL && errcap != 0)
    {
        strncpy(err, text, errcap - 1u);
        err[errcap - 1u] = '\0';
    }
}

tape_src_t *tape_src_open(const uint8_t *data, size_t size, char *err,
                          size_t errcap)
{
    tape_src_t *src = (tape_src_t *)calloc(1, sizeof(*src));

    if (src == NULL)
    {
        set_err(err, errcap, "Out of memory");
        return NULL;
    }
    if (tape_parse_edges(data, size, &src->edges, &src->count) != 0)
    {
        free(src);
        set_err(err, errcap, "Out of memory");
        return NULL;
    }
    return src;
}

void tape_src_close(tape_src_t *src)
{
    if (src != NULL)
    {
        free(src->edges);
        free(src);
    }
}

int tape_src_peek(tape_src_t *src, uint64_t *edge)
{
    if (src == NULL || src->next >= src->count)
    {
        return 0;
    }
    *edge = src->edges[src->next];
    return 1;
}

void tape_src_advance(tape_src_t *src)
{
    if (src != NULL && src->next < src->count)
    {
        src->next++;
    }
}

void tape_src_rewind(tape_src_t *src)
{
    if (src != NULL)
    {
        src->next = 0;
    }
}

uint64_t tape_src_position(const tape_src_t *src)
{
    return src != NULL && src->next != 0 ? src->edges[src->next - 1u] : 0;
}

uint64_t tape_src_length(const tape_src_t *src)
{
    return src != NULL && src->count != 0 ? src->edges[src->count - 1u] : 0;
}

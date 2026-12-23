#include "tape.h"

#include <stdlib.h>

int tape_parse_edges(const uint8_t *data, size_t size, uint64_t **out_edges,
                     size_t *out_count)
{
    size_t pos = 0;
    size_t count = 0;
    size_t cap = 0;
    uint64_t *edges = NULL;
    uint64_t last = 0;

    while (pos < size)
    {
        size_t start = pos;
        while (pos < size && data[pos] != '\n')
        {
            pos++;
        }
        if (data[start] >= '0' && data[start] <= '9')
        {
            uint64_t tick = 0;
            size_t i = start;
            while (i < pos && data[i] >= '0' && data[i] <= '9')
            {
                tick = tick * 10u + (uint64_t)(data[i] - '0');
                i++;
            }
            if (i < pos && data[i] == ' ' && (count == 0 || tick > last))
            {
                if (count == cap)
                {
                    size_t next_cap = cap != 0 ? cap * 2u : 4096u;
                    uint64_t *grown = (uint64_t *)realloc(
                        edges, next_cap * sizeof(*edges));
                    if (grown == NULL)
                    {
                        free(edges);
                        return -1;
                    }
                    edges = grown;
                    cap = next_cap;
                }
                edges[count++] = tick;
                last = tick;
            }
        }
        pos++;
    }
    *out_edges = edges;
    *out_count = count;
    return 0;
}

void tape_edges_push(tape_edges_t *list, uint64_t tick)
{
    if (list->count == list->cap)
    {
        size_t next_cap = list->cap != 0 ? list->cap * 2u : 8192u;
        uint64_t *grown = (uint64_t *)realloc(list->v,
                                              next_cap * sizeof(*grown));

        if (grown == NULL)
        {
            return;
        }
        list->v = grown;
        list->cap = next_cap;
    }
    list->v[list->count++] = tick;
}

void tape_edges_free(tape_edges_t *list)
{
    free(list->v);
    list->v = NULL;
    list->count = 0;
    list->cap = 0;
}

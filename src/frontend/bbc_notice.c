#include "bbc_notice.h"

#include <string.h>

static const char *const k_kind[BBC_NOTICE_KINDS] = {
    "viewer", "control", "disc",    "card",    "network",
    "menu",   "timing",  "input",   "machine", "error"};

static const char *const k_level[BBC_NOTICE_LEVELS] = {"show", "log",
                                                       "quiet"};

void bbc_notice_defaults(bbc_notice_levels_t *levels)
{
    for (int k = 0; k < BBC_NOTICE_KINDS; k++)
    {
        levels->level[k] = BBC_NOTICE_LOG;
    }
    levels->level[BBC_NOTICE_VIEWER] = BBC_NOTICE_SHOW;
    levels->level[BBC_NOTICE_CONTROL] = BBC_NOTICE_SHOW;
    levels->level[BBC_NOTICE_DISC] = BBC_NOTICE_SHOW;
    levels->level[BBC_NOTICE_NETWORK] = BBC_NOTICE_SHOW;
    levels->level[BBC_NOTICE_ERROR] = BBC_NOTICE_SHOW;
}

bbc_notice_level_t bbc_notice_level(const bbc_notice_levels_t *levels,
                                    bbc_notice_kind_t kind)
{
    if (kind == BBC_NOTICE_ERROR || (unsigned)kind >= BBC_NOTICE_KINDS ||
        levels->level[kind] >= BBC_NOTICE_LEVELS)
    {
        return BBC_NOTICE_SHOW;
    }
    return (bbc_notice_level_t)levels->level[kind];
}

const char *bbc_notice_kind_name(bbc_notice_kind_t kind)
{
    return (unsigned)kind < BBC_NOTICE_KINDS ? k_kind[kind] : "";
}

const char *bbc_notice_level_name(bbc_notice_level_t level)
{
    return (unsigned)level < BBC_NOTICE_LEVELS ? k_level[level] : "";
}

int bbc_notice_kind_parse(const char *name)
{
    for (int k = 0; k < BBC_NOTICE_KINDS; k++)
    {
        if (strcmp(name, k_kind[k]) == 0)
        {
            return k;
        }
    }
    return -1;
}

int bbc_notice_level_parse(const char *name)
{
    for (int l = 0; l < BBC_NOTICE_LEVELS; l++)
    {
        if (strcmp(name, k_level[l]) == 0)
        {
            return l;
        }
    }
    return -1;
}

int bbc_notice_set(bbc_notice_levels_t *levels, bbc_notice_kind_t kind,
                   bbc_notice_level_t level)
{
    if ((unsigned)kind >= BBC_NOTICE_KINDS ||
        (unsigned)level >= BBC_NOTICE_LEVELS)
    {
        return -1;
    }
    if (kind == BBC_NOTICE_ERROR && level != BBC_NOTICE_SHOW)
    {
        return -1;
    }
    levels->level[kind] = (uint8_t)level;
    return 0;
}

bbc_notice_level_t bbc_notice_post(bbc_notice_queue_t *queue,
                                   const bbc_notice_levels_t *levels,
                                   bbc_notice_kind_t kind, const char *text)
{
    bbc_notice_level_t level = bbc_notice_level(levels, kind);

    if (level == BBC_NOTICE_SHOW)
    {
        unsigned slot;

        if (queue->count == BBC_NOTICE_QUEUE)
        {
            /* Full: the oldest, which may be on show, makes way. */
            queue->head = (queue->head + 1u) % BBC_NOTICE_QUEUE;
            queue->count--;
            queue->since = 0;
        }
        slot = (queue->head + queue->count) % BBC_NOTICE_QUEUE;
        strncpy(queue->text[slot], text, BBC_NOTICE_TEXT_MAX);
        queue->text[slot][BBC_NOTICE_TEXT_MAX] = '\0';
        queue->count++;
    }
    return level;
}

const char *bbc_notice_current(bbc_notice_queue_t *queue, uint64_t now)
{
    if (queue->count != 0u && queue->since != 0u &&
        now - queue->since >= BBC_NOTICE_SHOWN_US)
    {
        queue->head = (queue->head + 1u) % BBC_NOTICE_QUEUE;
        queue->count--;
        queue->since = 0;
    }
    if (queue->count == 0u)
    {
        return NULL;
    }
    if (queue->since == 0u)
    {
        queue->since = now != 0u ? now : 1u;
    }
    return queue->text[queue->head];
}

#include "crashrec.h"

#include <string.h>

#include "format.h"

#define MAGIC "crash record 1\n"

size_t crashrec_format(char *out, size_t cap, const crashrec_t *rec)
{
    size_t used;
    size_t room;
    size_t tail = rec->tail != NULL ? strlen(rec->tail) : 0;
    int n;

    if (cap == 0)
    {
        return 0;
    }
    n = bbc_snprintf(out, cap,
                     MAGIC "cause: %s\nbuild: %s\nuptime_s: %u\nfields: %u\nlog:\n",
                     rec->cause != NULL ? rec->cause : "",
                     rec->build != NULL ? rec->build : "unknown",
                     (unsigned)rec->uptime_s, (unsigned)rec->fields);
    if (n < 0 || (size_t)n >= cap)
    {
        out[cap - 1] = '\0';
        return cap - 1;
    }
    used = (size_t)n;
    room = cap - 1 - used;
    if (tail > room)
    {
        /* Keep the end, from the start of a line. */
        const char *from = rec->tail + (tail - room);
        const char *nl = from;

        while (nl < rec->tail + tail && *nl != '\n')
        {
            nl++;
        }

        if (nl + 1 < rec->tail + tail)
        {
            from = nl + 1;
        }
        tail = (size_t)(rec->tail + tail - from);
        memcpy(out + used, from, tail);
    }
    else if (tail > 0)
    {
        memcpy(out + used, rec->tail, tail);
    }
    used += tail;
    out[used] = '\0';
    return used;
}

void crashrec_cause(const char *log, size_t len, char *out, size_t cap)
{
    size_t end = len;
    size_t start;
    size_t n;

    if (cap == 0)
    {
        return;
    }
    while (end > 0 && (log[end - 1] == '\n' || log[end - 1] == '\r' ||
                       log[end - 1] == ' '))
    {
        end--;
    }
    start = end;
    while (start > 0 && log[start - 1] != '\n')
    {
        start--;
    }
    n = end - start;
    if (n > cap - 1)
    {
        n = cap - 1;
    }
    memcpy(out, log + start, n);
    out[n] = '\0';
}

int crashrec_get(const char *text, const char *key, char *out, size_t cap)
{
    size_t klen = strlen(key);

    if (cap == 0)
    {
        return -1;
    }
    out[0] = '\0';
    if (strncmp(text, MAGIC, sizeof MAGIC - 1) != 0)
    {
        return -1;
    }
    for (const char *line = text + sizeof MAGIC - 1; *line != '\0';)
    {
        const char *end = strchr(line, '\n');
        size_t n = end != NULL ? (size_t)(end - line) : strlen(line);

        if (n > klen + 1 && strncmp(line, key, klen) == 0 && line[klen] == ':')
        {
            const char *v = line + klen + 1;

            while (*v == ' ')
            {
                v++;
            }
            n -= (size_t)(v - line);
            if (n > cap - 1)
            {
                n = cap - 1;
            }
            memcpy(out, v, n);
            out[n] = '\0';
            return 0;
        }
        if (n == 4 && strncmp(line, "log:", 4) == 0)
        {
            break;
        }
        line = end != NULL ? end + 1 : line + n;
    }
    return 0;
}

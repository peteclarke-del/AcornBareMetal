#ifndef CTL_TALK_H
#define CTL_TALK_H

/* Control port test helpers: feed text to a connection and read back what it
 * wrote. Header only, for tests that build a ctl_proto_t over their own ops. */

#include "ctl_proto.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                     \
    do                                                                  \
    {                                                                   \
        if (!(cond))                                                    \
        {                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                 \
        }                                                               \
    } while (0)

static char talk_reply[CTL_OUT_SIZE + 1];

/* Take everything the connection has queued. */
static inline const char *ctl_drain(ctl_proto_t *p)
{
    size_t total = 0;
    size_t n;
    const uint8_t *out;

    while ((out = ctl_proto_pending(p, &n)), n > 0)
    {
        memcpy(talk_reply + total, out, n);
        total += n;
        ctl_proto_sent(p, n);
    }
    talk_reply[total] = '\0';
    return talk_reply;
}

/* Feed text and return the reply. The text must be taken whole. */
static inline const char *ctl_talk(ctl_proto_t *p, const char *text)
{
    size_t len = strlen(text);

    CHECK(ctl_proto_receive(p, (const uint8_t *)text, len) == len);
    return ctl_drain(p);
}

/* Run the pump until a get or capture has finished, collecting its output. */
static inline const char *ctl_pump_all(ctl_proto_t *p)
{
    static char all[4 * CTL_OUT_SIZE];
    size_t total = 0;

    all[0] = '\0';
    for (int pass = 0; pass < 1000 && p->xfer.kind != CTL_XFER_NONE; pass++)
    {
        size_t n;
        const uint8_t *data;

        ctl_proto_pump(p);
        data = ctl_proto_pending(p, &n);
        if (total + n < sizeof all)
        {
            memcpy(all + total, data, n);
            total += n;
        }
        ctl_proto_sent(p, n);
    }
    all[total] = '\0';
    return all;
}

#endif

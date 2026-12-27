#ifndef BBC_LOGQ_H
#define BBC_LOGQ_H
/* A small byte queue that takes log text from any core or interrupt and
 * hands it to the one context that draws. put() never draws or blocks for
 * long: a flag guards the copy, and text that does not fit is dropped whole
 * so a line is never cut in the middle by a full queue. */
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BBC_LOGQ_SIZE 2048u

typedef struct
{
    volatile int lock;
    unsigned head; /* next byte to take */
    unsigned used;
    unsigned dropped; /* texts that did not fit, since the last take */
    char data[BBC_LOGQ_SIZE];
} bbc_logq_t;

void bbc_logq_init(bbc_logq_t *q);

/* Queue text. Returns 0 when there was no room for all of it. */
int bbc_logq_put(bbc_logq_t *q, const char *text, size_t len);

/* Move up to cap bytes out, oldest first; returns how many. */
size_t bbc_logq_take(bbc_logq_t *q, char *out, size_t cap);

#ifdef __cplusplus
}
#endif

#endif

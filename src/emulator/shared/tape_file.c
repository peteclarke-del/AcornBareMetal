#include "tape_file.h"

#include "inflate.h"
#include "tape_uef.h"

#include <stdlib.h>
#include <string.h>

#define MAX_TAPE_BYTES (64u * 1024u * 1024u)

static const uint8_t blank_uef[] = {
    'U', 'E', 'F', ' ', 'F', 'i', 'l', 'e', '!', 0, 10, 0,
    /* origin chunk &0000 */
    0, 0, 15, 0, 0, 0, 'A', 'c', 'o', 'r', 'n', ' ', 'e', 'm', 'u', 'l', 'a',
    't', 'o', 'r', 0};

int tape_file_blank(uint8_t **out, size_t *out_len)
{
    *out = (uint8_t *)malloc(sizeof(blank_uef));
    if (*out == NULL)
    {
        return TAPE_FILE_NOMEM;
    }
    memcpy(*out, blank_uef, sizeof(blank_uef));
    *out_len = sizeof(blank_uef);
    return TAPE_FILE_OK;
}

int tape_file_append(const uint8_t *file, size_t size, const uint8_t *chunks,
                     size_t chunks_len, uint8_t **out, size_t *out_len)
{
    uint8_t *plain = NULL;
    size_t plain_len = 0;
    int gz = inflate_is_gzip(file, size);
    tape_uef_t g;
    uint8_t *joined;

    if (gz)
    {
        int rc = inflate_gzip(file, size, &plain, &plain_len, MAX_TAPE_BYTES);

        if (rc != INFLATE_OK)
        {
            return rc == INFLATE_NOMEM    ? TAPE_FILE_NOMEM
                   : rc == INFLATE_TOO_BIG ? TAPE_FILE_TOO_BIG
                                           : TAPE_FILE_NOT_UEF;
        }
        file = plain;
        size = plain_len;
    }
    if (tape_uef_init(&g, file, size) != 0)
    {
        free(plain);
        return TAPE_FILE_NOT_UEF;
    }
    if (g.end + chunks_len > MAX_TAPE_BYTES)
    {
        free(plain);
        return TAPE_FILE_TOO_BIG;
    }
    joined = (uint8_t *)malloc(g.end + chunks_len);
    if (joined == NULL)
    {
        free(plain);
        return TAPE_FILE_NOMEM;
    }
    memcpy(joined, file, g.end);
    memcpy(joined + g.end, chunks, chunks_len);
    plain_len = g.end + chunks_len;
    free(plain);
    if (gz)
    {
        *out = inflate_gzip_stored(joined, plain_len, out_len);
        free(joined);
        return *out != NULL ? TAPE_FILE_OK : TAPE_FILE_NOMEM;
    }
    *out = joined;
    *out_len = plain_len;
    return TAPE_FILE_OK;
}

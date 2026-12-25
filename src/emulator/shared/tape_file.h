#ifndef TAPE_FILE_H
#define TAPE_FILE_H

/* Whole-file operations on UEF tapes, for putting recorded chunks back on the
 * card. A gzip UEF stays gzip (written as stored blocks, which any reader
 * accepts), a plain one stays plain. */

#include <stddef.h>
#include <stdint.h>

typedef enum
{
    TAPE_FILE_OK = 0,
    TAPE_FILE_NOMEM = -1,
    TAPE_FILE_NOT_UEF = -2, /* CSW, capture text or damaged: read only */
    TAPE_FILE_TOO_BIG = -3
} tape_file_status_t;

/* Build a new tape file: file with chunks added after its last whole chunk.
 * On success *out is malloc'd. */
int tape_file_append(const uint8_t *file, size_t size, const uint8_t *chunks,
                     size_t chunks_len, uint8_t **out, size_t *out_len);

/* An empty plain UEF. */
int tape_file_blank(uint8_t **out, size_t *out_len);

#endif

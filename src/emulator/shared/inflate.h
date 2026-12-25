#ifndef INFLATE_H
#define INFLATE_H

/* DEFLATE (RFC 1951) and gzip (RFC 1952) decoding for untrusted input. Every
 * read is bounds checked and the output is capped, so a hostile file fails
 * instead of overrunning or exhausting memory. */

#include <stddef.h>
#include <stdint.h>

typedef enum
{
    INFLATE_OK = 0,
    INFLATE_NOMEM = -1,
    INFLATE_TRUNCATED = -2, /* input ended early */
    INFLATE_CORRUPT = -3,   /* bad block, code, distance or header */
    INFLATE_TOO_BIG = -4,   /* output would pass max_out */
    INFLATE_CHECKSUM = -5   /* gzip CRC-32 or length mismatch */
} inflate_status_t;

/* Decode a raw DEFLATE stream. On success *out is a malloc'd buffer of
 * *out_len bytes (never NULL) that the caller frees. */
int inflate_raw(const uint8_t *in, size_t in_len, uint8_t **out,
                size_t *out_len, size_t max_out);

/* Decode a one-member gzip file, checking its CRC-32 and length. */
int inflate_gzip(const uint8_t *in, size_t in_len, uint8_t **out,
                 size_t *out_len, size_t max_out);

/* Wrap data in a gzip file made of stored (uncompressed) blocks, which every
 * gzip reader accepts. Returns a malloc'd buffer of *out_len bytes, or NULL
 * when out of memory. */
uint8_t *inflate_gzip_stored(const uint8_t *data, size_t len, size_t *out_len);

/* True if the data starts with the gzip magic. */
int inflate_is_gzip(const uint8_t *data, size_t size);

/* CRC-32 (the gzip polynomial) of a block, continuing from crc (0 to start). */
uint32_t inflate_crc32(uint32_t crc, const uint8_t *data, size_t len);

#endif

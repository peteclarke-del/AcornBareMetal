#ifndef BBC_SHA256_H
#define BBC_SHA256_H

#include <stddef.h>
#include <stdint.h>

typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    unsigned char data[64];
    size_t datalen;
} bbc_sha256_ctx_t;

void bbc_sha256_init(bbc_sha256_ctx_t *ctx);
void bbc_sha256_update(bbc_sha256_ctx_t *ctx, const void *data, size_t len);
void bbc_sha256_final(bbc_sha256_ctx_t *ctx, unsigned char hash[32]);
void bbc_sha256_hex(const unsigned char hash[32], char out[65]);

#endif

#include "sha256.h"

#include <string.h>

static const uint32_t s_k[64] = {
    0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u,
    0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
    0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u,
    0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
    0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu,
    0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
    0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
    0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
    0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u,
    0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
    0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u,
    0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
    0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u,
    0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
    0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u,
    0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u
};

static uint32_t rotr(uint32_t value, unsigned bits)
{
    return (value >> bits) | (value << (32u - bits));
}

static void transform(bbc_sha256_ctx_t *ctx, const unsigned char block[64])
{
    uint32_t m[64];
    uint32_t a, b, c, d, e, f, g, h;

    for (size_t i = 0; i < 16u; i++) {
        m[i] = ((uint32_t)block[i * 4u] << 24) |
               ((uint32_t)block[i * 4u + 1u] << 16) |
               ((uint32_t)block[i * 4u + 2u] << 8) |
               ((uint32_t)block[i * 4u + 3u]);
    }
    for (size_t i = 16u; i < 64u; i++) {
        uint32_t s0 = rotr(m[i - 15u], 7u) ^ rotr(m[i - 15u], 18u) ^
                      (m[i - 15u] >> 3);
        uint32_t s1 = rotr(m[i - 2u], 17u) ^ rotr(m[i - 2u], 19u) ^
                      (m[i - 2u] >> 10);
        m[i] = m[i - 16u] + s0 + m[i - 7u] + s1;
    }

    a = ctx->state[0];
    b = ctx->state[1];
    c = ctx->state[2];
    d = ctx->state[3];
    e = ctx->state[4];
    f = ctx->state[5];
    g = ctx->state[6];
    h = ctx->state[7];

    for (size_t i = 0; i < 64u; i++) {
        uint32_t s1 = rotr(e, 6u) ^ rotr(e, 11u) ^ rotr(e, 25u);
        uint32_t ch = (e & f) ^ (~e & g);
        uint32_t t1 = h + s1 + ch + s_k[i] + m[i];
        uint32_t s0 = rotr(a, 2u) ^ rotr(a, 13u) ^ rotr(a, 22u);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = s0 + maj;

        h = g;
        g = f;
        f = e;
        e = d + t1;
        d = c;
        c = b;
        b = a;
        a = t1 + t2;
    }

    ctx->state[0] += a;
    ctx->state[1] += b;
    ctx->state[2] += c;
    ctx->state[3] += d;
    ctx->state[4] += e;
    ctx->state[5] += f;
    ctx->state[6] += g;
    ctx->state[7] += h;
}

void bbc_sha256_init(bbc_sha256_ctx_t *ctx)
{
    ctx->datalen = 0;
    ctx->bitlen = 0;
    ctx->state[0] = 0x6a09e667u;
    ctx->state[1] = 0xbb67ae85u;
    ctx->state[2] = 0x3c6ef372u;
    ctx->state[3] = 0xa54ff53au;
    ctx->state[4] = 0x510e527fu;
    ctx->state[5] = 0x9b05688cu;
    ctx->state[6] = 0x1f83d9abu;
    ctx->state[7] = 0x5be0cd19u;
}

void bbc_sha256_update(bbc_sha256_ctx_t *ctx, const void *data, size_t len)
{
    const unsigned char *bytes = (const unsigned char *)data;

    ctx->bitlen += (uint64_t)len * 8u;
    for (size_t i = 0; i < len; i++) {
        ctx->data[ctx->datalen++] = bytes[i];
        if (ctx->datalen == 64u) {
            transform(ctx, ctx->data);
            ctx->datalen = 0;
        }
    }
}

void bbc_sha256_final(bbc_sha256_ctx_t *ctx, unsigned char hash[32])
{
    size_t i = ctx->datalen;

    if (i < 56u) {
        ctx->data[i++] = 0x80u;
        while (i < 56u) {
            ctx->data[i++] = 0;
        }
    } else {
        ctx->data[i++] = 0x80u;
        while (i < 64u) {
            ctx->data[i++] = 0;
        }
        transform(ctx, ctx->data);
        memset(ctx->data, 0, 56u);
    }
    for (size_t j = 0; j < 8u; j++) {
        ctx->data[63u - j] = (unsigned char)(ctx->bitlen >> (j * 8u));
    }
    transform(ctx, ctx->data);
    for (size_t j = 0; j < 8u; j++) {
        hash[j * 4u] = (unsigned char)(ctx->state[j] >> 24);
        hash[j * 4u + 1u] = (unsigned char)(ctx->state[j] >> 16);
        hash[j * 4u + 2u] = (unsigned char)(ctx->state[j] >> 8);
        hash[j * 4u + 3u] = (unsigned char)(ctx->state[j]);
    }
}

void bbc_sha256_hex(const unsigned char hash[32], char out[65])
{
    static const char digits[] = "0123456789abcdef";

    for (size_t i = 0; i < 32u; i++) {
        out[i * 2u] = digits[hash[i] >> 4];
        out[i * 2u + 1u] = digits[hash[i] & 0x0fu];
    }
    out[64] = '\0';
}

#include "ctl_auth.h"

#include <string.h>

#include "../harness/sha256.h"

#define BLOCK 64

void ctl_hmac_sha256(const void *key, size_t key_len, const void *msg,
                     size_t msg_len, unsigned char out[32])
{
    unsigned char k[BLOCK];
    unsigned char pad[BLOCK];
    unsigned char inner[32];
    bbc_sha256_ctx_t c;

    memset(k, 0, sizeof k);
    if (key_len > BLOCK)
    {
        bbc_sha256_init(&c);
        bbc_sha256_update(&c, key, key_len);
        bbc_sha256_final(&c, k);
    }
    else if (key_len > 0)
    {
        memcpy(k, key, key_len);
    }
    for (int i = 0; i < BLOCK; i++)
    {
        pad[i] = (unsigned char)(k[i] ^ 0x36);
    }
    bbc_sha256_init(&c);
    bbc_sha256_update(&c, pad, BLOCK);
    bbc_sha256_update(&c, msg, msg_len);
    bbc_sha256_final(&c, inner);
    for (int i = 0; i < BLOCK; i++)
    {
        pad[i] = (unsigned char)(k[i] ^ 0x5c);
    }
    bbc_sha256_init(&c);
    bbc_sha256_update(&c, pad, BLOCK);
    bbc_sha256_update(&c, inner, 32);
    bbc_sha256_final(&c, out);
}

void ctl_auth_response(const char *password, const char *nonce_hex,
                       char out[65])
{
    unsigned char mac[32];

    ctl_hmac_sha256(password, strlen(password), nonce_hex, strlen(nonce_hex),
                    mac);
    bbc_sha256_hex(mac, out);
}

int ctl_auth_verify(const char *password, const char *nonce_hex,
                    const char *reply)
{
    char want[65];
    unsigned diff = 0;

    ctl_auth_response(password, nonce_hex, want);
    for (int i = 0; i < 64; i++)
    {
        char c = reply[i];

        if (c == '\0')
        {
            return 0;
        }
        if (c >= 'A' && c <= 'F')
        {
            c = (char)(c - 'A' + 'a');
        }
        diff |= (unsigned)(c ^ want[i]);
    }
    return diff == 0 && reply[64] == '\0';
}

int ctl_password_valid(const char *password)
{
    return password != NULL && strlen(password) >= CTL_PASSWORD_MIN;
}

static int is_blocked(const ctl_authfail_entry_t *e, uint32_t now_ms)
{
    return e->failures >= CTL_AUTH_FAIL_LIMIT &&
           (int32_t)(now_ms - e->until_ms) < 0;
}

/* A few failures are forgotten after a block's time; an address that was
 * blocked is remembered for CTL_AUTH_MEMORY_MS so the next block is longer. */
static int is_stale(const ctl_authfail_entry_t *e, uint32_t now_ms)
{
    uint32_t keep = e->failures < CTL_AUTH_FAIL_LIMIT ? CTL_AUTH_BLOCK_MS
                                                      : CTL_AUTH_MEMORY_MS;

    return !is_blocked(e, now_ms) && now_ms - e->last_ms > keep;
}

static ctl_authfail_entry_t *find(ctl_authfail_t *t, uint32_t addr, uint32_t now_ms)
{
    for (int i = 0; i < CTL_AUTH_TABLE; i++)
    {
        ctl_authfail_entry_t *e = &t->e[i];

        if (e->used != 0 && e->addr == addr)
        {
            if (is_stale(e, now_ms))
            {
                e->used = 0;
                return NULL;
            }
            return e;
        }
    }
    return NULL;
}

int ctl_authfail_blocked(ctl_authfail_t *t, uint32_t addr, uint32_t now_ms)
{
    ctl_authfail_entry_t *e = find(t, addr, now_ms);

    return e != NULL && is_blocked(e, now_ms);
}

/* A free or stale slot, else the unblocked entry that failed longest ago,
 * else the block that ends first. */
static ctl_authfail_entry_t *take_slot(ctl_authfail_t *t, uint32_t now_ms)
{
    ctl_authfail_entry_t *pick = NULL;

    for (int i = 0; i < CTL_AUTH_TABLE; i++)
    {
        ctl_authfail_entry_t *e = &t->e[i];

        if (e->used == 0 || is_stale(e, now_ms))
        {
            return e;
        }
        if (is_blocked(e, now_ms))
        {
            continue;
        }
        if (pick == NULL || (int32_t)(e->last_ms - pick->last_ms) < 0)
        {
            pick = e;
        }
    }
    if (pick != NULL)
    {
        return pick;
    }
    pick = &t->e[0];
    for (int i = 1; i < CTL_AUTH_TABLE; i++)
    {
        if ((int32_t)(t->e[i].until_ms - pick->until_ms) < 0)
        {
            pick = &t->e[i];
        }
    }
    return pick;
}

void ctl_authfail_record(ctl_authfail_t *t, uint32_t addr, uint32_t now_ms)
{
    ctl_authfail_entry_t *e = find(t, addr, now_ms);

    if (e == NULL)
    {
        e = take_slot(t, now_ms);
        memset(e, 0, sizeof *e);
        e->used = 1;
        e->addr = addr;
    }
    if (e->failures < 250)
    {
        e->failures++;
    }
    e->last_ms = now_ms;
    if (e->failures >= CTL_AUTH_FAIL_LIMIT && e->failures % CTL_AUTH_FAIL_LIMIT == 0)
    {
        /* Each further run of failures doubles the block, up to an hour. */
        unsigned doublings = (unsigned)e->failures / CTL_AUTH_FAIL_LIMIT - 1u;
        uint32_t block = doublings >= 6u ? CTL_AUTH_BLOCK_MAX_MS
                                         : CTL_AUTH_BLOCK_MS << doublings;

        e->until_ms = now_ms + (block > CTL_AUTH_BLOCK_MAX_MS ? CTL_AUTH_BLOCK_MAX_MS : block);
    }
}

void ctl_authfail_clear(ctl_authfail_t *t, uint32_t addr)
{
    for (int i = 0; i < CTL_AUTH_TABLE; i++)
    {
        if (t->e[i].used != 0 && t->e[i].addr == addr)
        {
            t->e[i].used = 0;
        }
    }
}

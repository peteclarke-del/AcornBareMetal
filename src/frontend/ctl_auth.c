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

static ctl_authfail_entry_t *find(ctl_authfail_t *t, uint32_t addr)
{
    for (int i = 0; i < CTL_AUTH_TABLE; i++)
    {
        if (t->e[i].used != 0 && t->e[i].addr == addr)
        {
            return &t->e[i];
        }
    }
    return NULL;
}

int ctl_authfail_blocked(ctl_authfail_t *t, uint32_t addr, uint32_t now_ms)
{
    ctl_authfail_entry_t *e = find(t, addr);

    if (e == NULL || e->failures < CTL_AUTH_FAIL_LIMIT)
    {
        return 0;
    }
    if ((int32_t)(now_ms - e->until_ms) >= 0)
    {
        e->used = 0;
        return 0;
    }
    return 1;
}

void ctl_authfail_record(ctl_authfail_t *t, uint32_t addr, uint32_t now_ms)
{
    ctl_authfail_entry_t *e = find(t, addr);

    if (e == NULL)
    {
        /* A free slot, else the one whose block ends first. */
        int pick = 0;

        for (int i = 0; i < CTL_AUTH_TABLE; i++)
        {
            if (t->e[i].used == 0)
            {
                pick = i;
                break;
            }
            if ((int32_t)(t->e[i].until_ms - t->e[pick].until_ms) < 0)
            {
                pick = i;
            }
        }
        e = &t->e[pick];
        memset(e, 0, sizeof *e);
        e->used = 1;
        e->addr = addr;
    }
    if (e->failures < 255)
    {
        e->failures++;
    }
    if (e->failures >= CTL_AUTH_FAIL_LIMIT)
    {
        e->until_ms = now_ms + CTL_AUTH_BLOCK_MS;
    }
    else
    {
        e->until_ms = now_ms;
    }
}

void ctl_authfail_clear(ctl_authfail_t *t, uint32_t addr)
{
    ctl_authfail_entry_t *e = find(t, addr);

    if (e != NULL)
    {
        e->used = 0;
    }
}

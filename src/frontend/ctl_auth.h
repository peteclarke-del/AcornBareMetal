#ifndef CTL_AUTH_H
#define CTL_AUTH_H

/* Login for the control port: HMAC-SHA256 of the connection's nonce keyed
 * with the password, the minimum password length, and a small table that
 * refuses an address after repeated failures. Portable C. */

#include <stddef.h>
#include <stdint.h>

#define CTL_PASSWORD_MIN 8
#define CTL_AUTH_FAIL_LIMIT 5
#define CTL_AUTH_BLOCK_MS 60000u
#define CTL_AUTH_TABLE 8

void ctl_hmac_sha256(const void *key, size_t key_len, const void *msg,
                     size_t msg_len, unsigned char out[32]);

/* The 64 hex digits a client sends for this password and nonce. */
void ctl_auth_response(const char *password, const char *nonce_hex,
                       char out[65]);

/* 1 when a client's reply matches; compares without an early exit. */
int ctl_auth_verify(const char *password, const char *nonce_hex,
                    const char *reply);

/* A usable control password: at least CTL_PASSWORD_MIN bytes. */
int ctl_password_valid(const char *password);

typedef struct
{
    uint32_t addr;
    uint32_t until_ms;
    uint8_t failures;
    uint8_t used;
} ctl_authfail_entry_t;

typedef struct
{
    ctl_authfail_entry_t e[CTL_AUTH_TABLE];
} ctl_authfail_t;

/* 1 while the address is refused. */
int ctl_authfail_blocked(ctl_authfail_t *t, uint32_t addr, uint32_t now_ms);
/* Count a failed login; the fifth blocks the address for a minute. */
void ctl_authfail_record(ctl_authfail_t *t, uint32_t addr, uint32_t now_ms);
void ctl_authfail_clear(ctl_authfail_t *t, uint32_t addr);

#endif

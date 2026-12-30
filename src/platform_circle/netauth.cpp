#include "netauth.h"

extern "C" {
#include "ctl_auth.h"
}

#include "circle_hal.h"

static ctl_authfail_t s_fails;

static uint32_t now_ms(void)
{
    return (uint32_t)(bbc_circle_now_ns() / 1000000u);
}

uint32_t bbc_net_address_key(const CIPAddress &ip)
{
    const u8 *b = ip.Get();

    return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) |
           ((uint32_t)b[2] << 8) | b[3];
}

bool bbc_net_blocked(uint32_t key)
{
    return ctl_authfail_blocked(&s_fails, key, now_ms()) != 0;
}

void bbc_net_login_failed(uint32_t key)
{
    ctl_authfail_record(&s_fails, key, now_ms());
}

void bbc_net_login_ok(uint32_t key)
{
    ctl_authfail_clear(&s_fails, key);
}

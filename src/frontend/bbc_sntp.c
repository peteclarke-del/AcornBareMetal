#include "bbc_sntp.h"

#include <string.h>

#define NTP_TO_UNIX 2208988800ull /* seconds from 1900 to 1970 */
#define UNIX_FLOOR 1767225600ull /* 2026-01-01: no genuine reply is older */

static void put32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get32(const uint8_t *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

size_t bbc_sntp_query(uint8_t pkt[BBC_SNTP_PACKET], uint64_t tx_marker)
{
    memset(pkt, 0, BBC_SNTP_PACKET);
    pkt[0] = (4 << 3) | 3; /* no warning, version 4, client */
    put32(pkt + 40, (uint32_t)(tx_marker >> 32));
    put32(pkt + 44, (uint32_t)tx_marker);
    return BBC_SNTP_PACKET;
}

bbc_sntp_result_t bbc_sntp_parse(const uint8_t *pkt, size_t len, uint64_t tx_marker, uint64_t *unix_s)
{
    if (len < BBC_SNTP_PACKET)
        return BBC_SNTP_SHORT;
    /* The originate check comes first: a stray packet from the server's
     * address, a refusal included, must not end the exchange. */
    if (get32(pkt + 24) != (uint32_t)(tx_marker >> 32) || get32(pkt + 28) != (uint32_t)tx_marker)
        return BBC_SNTP_NO_MATCH;
    unsigned mode = pkt[0] & 7, version = (pkt[0] >> 3) & 7, leap = pkt[0] >> 6;
    if (mode != 4 && mode != 5)
        return BBC_SNTP_BAD_MODE;
    if (version < 3)
        return BBC_SNTP_BAD_VERSION;
    if (leap == 3)
        return BBC_SNTP_ALARM;
    if (pkt[1] == 0 || pkt[1] > 15)
        return BBC_SNTP_KISS;
    uint32_t secs = get32(pkt + 40);
    if (secs == 0 && get32(pkt + 44) == 0)
        return BBC_SNTP_NO_TIME;
    uint64_t ntp = secs;
    if (!(secs & 0x80000000u))
        ntp += 1ull << 32;
    if (ntp < NTP_TO_UNIX)
        return BBC_SNTP_OUT_OF_RANGE;
    uint64_t t = ntp - NTP_TO_UNIX;
    if (t < UNIX_FLOOR)
        return BBC_SNTP_OUT_OF_RANGE;
    *unix_s = t;
    return BBC_SNTP_OK;
}

const char *bbc_sntp_result_text(bbc_sntp_result_t r)
{
    switch (r)
    {
    case BBC_SNTP_OK: return "ok";
    case BBC_SNTP_SHORT: return "short reply";
    case BBC_SNTP_BAD_MODE: return "not a server reply";
    case BBC_SNTP_BAD_VERSION: return "old protocol version";
    case BBC_SNTP_ALARM: return "server clock not synchronised";
    case BBC_SNTP_KISS: return "server refused the query";
    case BBC_SNTP_NO_MATCH: return "reply does not match the query";
    case BBC_SNTP_NO_TIME: return "reply carries no time";
    case BBC_SNTP_OUT_OF_RANGE: return "time before 2026";
    }
    return "unknown";
}

bbc_sntp_task_t bbc_sntp_task_action(int enabled, int net_ready, int task_alive, int hand_clock)
{
    if (enabled && net_ready && !task_alive && !hand_clock) {
        return BBC_SNTP_TASK_START;
    }
    return BBC_SNTP_TASK_NONE;
}

int bbc_sntp_gate_try_start(bbc_sntp_gate_t *gate, int enabled, int net_ready, int hand_clock)
{
    if (bbc_sntp_task_action(enabled, net_ready, gate->alive, hand_clock) != BBC_SNTP_TASK_START) {
        return 0;
    }
    gate->alive = 1;
    return 1;
}

void bbc_sntp_gate_finished(bbc_sntp_gate_t *gate)
{
    gate->alive = 0;
}

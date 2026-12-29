#ifndef BBC_SNTP_H
#define BBC_SNTP_H

/* SNTP packets (RFC 4330): the client query and the checks on a reply. No
 * I/O and no clock; the platform layer sends and receives. */

#include <stddef.h>
#include <stdint.h>

#define BBC_SNTP_PACKET 48

typedef enum
{
    BBC_SNTP_OK = 0,
    BBC_SNTP_SHORT,       /* fewer than 48 bytes */
    BBC_SNTP_BAD_MODE,    /* not a server or broadcast reply */
    BBC_SNTP_BAD_VERSION, /* version below 3 */
    BBC_SNTP_ALARM,       /* leap indicator 3: the server clock is not synchronised */
    BBC_SNTP_KISS,        /* stratum 0: the server refuses to answer */
    BBC_SNTP_NO_MATCH,    /* the reply does not answer our query */
    BBC_SNTP_NO_TIME,     /* the transmit timestamp is zero */
    BBC_SNTP_OUT_OF_RANGE /* a date before 2026 */
} bbc_sntp_result_t;

/* Build a client query. The transmit timestamp carries tx_marker, which the
 * server echoes in the originate field. Returns BBC_SNTP_PACKET. */
size_t bbc_sntp_query(uint8_t pkt[BBC_SNTP_PACKET], uint64_t tx_marker);

/* Check a reply to the query sent with tx_marker. On BBC_SNTP_OK, *unix_s is
 * the server time in seconds since 1970. NTP era 0 runs to 2036-02-07; a
 * seconds field with the top bit clear is taken as era 1. */
bbc_sntp_result_t bbc_sntp_parse(const uint8_t *pkt, size_t len, uint64_t tx_marker, uint64_t *unix_s);

/* Whether the platform should start the SNTP task now. A task that ends when
 * the setting is switched off or the clock is set by hand must be started
 * again when it is wanted. */
typedef enum
{
    BBC_SNTP_TASK_NONE = 0,
    BBC_SNTP_TASK_START
} bbc_sntp_task_t;

bbc_sntp_task_t bbc_sntp_task_action(int enabled, int net_ready, int task_alive, int hand_clock);

/* Whether a task exists, for one platform task. try_start returns 1, and
 * counts the task as alive, when one should be created now; the task calls
 * finished as it returns. */
typedef struct
{
    volatile int alive;
} bbc_sntp_gate_t;

int bbc_sntp_gate_try_start(bbc_sntp_gate_t *gate, int enabled, int net_ready, int hand_clock);
void bbc_sntp_gate_finished(bbc_sntp_gate_t *gate);

/* A short phrase for the log. */
const char *bbc_sntp_result_text(bbc_sntp_result_t r);

#endif

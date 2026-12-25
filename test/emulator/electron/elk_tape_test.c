#include "elk_tape.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                            \
    do                                                                         \
    {                                                                          \
        if (!(cond))                                                           \
        {                                                                      \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);             \
            failures++;                                                        \
        }                                                                      \
    } while (0)

/* Send a leader, three bytes and a trailer, then play the recording back. */
static void test_loopback(void)
{
    static const uint8_t data[] = {0x55, 0xA3, 0x00};
    elk_tape_t tx;
    elk_tape_t rx;
    size_t sent = 0;
    size_t count = 0;
    int level;
    uint64_t duration;
    const uint64_t *edges;
    char *text;
    size_t len = 0;
    uint8_t got[8];
    unsigned tones = 0;
    size_t received = 0;

    elk_tape_init(&tx);
    elk_tape_record_start(&tx);
    for (unsigned tick = 0; tick < 4000000u; tick++)
    {
        unsigned ev = elk_tape_tx_tick(&tx, 1);

        /* A byte is due once the leader has run for a second. */
        if (tick > 2000000u && sent < sizeof data &&
            (tx.tx_hold_full == 0) && (ev != 0u || sent == 0u))
        {
            elk_tape_tx_write(&tx, data[sent++]);
        }
    }
    CHECK(sent == sizeof data);
    edges = elk_tape_output(&tx, &count, &level, &duration);
    CHECK(count > 1000u);
    text = (char *)malloc(count * 24u + 16u);
    for (size_t i = 0; i < count; i++)
    {
        len += (size_t)sprintf(text + len, "%llu %d\n",
                               (unsigned long long)edges[i], (int)(i & 1u));
    }
    elk_tape_init(&rx);
    CHECK(elk_tape_load(&rx, (const uint8_t *)text, len, NULL, 0) == 0);
    for (unsigned tick = 0; tick < 4100000u; tick++)
    {
        unsigned ev = elk_tape_rx_tick(&rx);

        if ((ev & ELK_TAPE_EV_HIGH_TONE) != 0u)
        {
            tones++;
        }
        if ((ev & ELK_TAPE_EV_RX_BYTE) != 0u && received < sizeof got)
        {
            got[received++] = rx.rx_byte;
        }
    }
    CHECK(tones >= 1u);
    CHECK(received == sizeof data);
    CHECK(received == sizeof data && memcmp(got, data, sizeof data) == 0);
    free(text);
    elk_tape_free(&tx);
    elk_tape_free(&rx);
}

/* An empty image takes the tape out. */
static void test_eject(void)
{
    static const uint8_t none[1] = {0};
    elk_tape_t t;

    elk_tape_init(&t);
    CHECK(elk_tape_load(&t, (const uint8_t *)"1000 1\n", 7, NULL, 0) == 0);
    CHECK(elk_tape_loaded(&t) != 0);
    CHECK(elk_tape_load(&t, none, 0, NULL, 0) == 0);
    CHECK(elk_tape_loaded(&t) == 0);
    elk_tape_free(&t);
}

int main(void)
{
    test_loopback();
    test_eject();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("elk tape tests passed\n");
    return 0;
}

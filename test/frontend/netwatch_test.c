/* Unit tests for the network state machine. */
#include "bbc_netwatch.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

#define S(n) ((uint64_t)(n) * 1000000u)

static bbc_nw_input_t input(int device, int link, int bound)
{
    bbc_nw_input_t in;
    memset(&in, 0, sizeof in);
    in.device = device;
    in.link = link;
    in.bound = bound;
    in.full_duplex = -1;
    if (bound)
    {
        uint8_t ip[4] = {192, 168, 0, 16}, mask[4] = {255, 255, 255, 0}, gw[4] = {192, 168, 0, 1};
        memcpy(in.ip, ip, 4);
        memcpy(in.mask, mask, 4);
        memcpy(in.gateway, gw, 4);
        memcpy(in.dns, gw, 4);
        in.lease_s = 86400;
    }
    return in;
}

static void test_off(void)
{
    bbc_nw_t nw;
    bbc_nw_event_t ev;
    bbc_nw_input_t in = input(1, 1, 1);

    bbc_nw_init(&nw, 0);
    CHECK(nw.state == NW_OFF);
    CHECK(bbc_nw_update(&nw, &in, S(1), &ev) == 0);
    CHECK(nw.state == NW_OFF);
    bbc_nw_set_enabled(&nw, 1, S(2));
    CHECK(nw.state == NW_NO_DEVICE);
    bbc_nw_set_enabled(&nw, 0, S(3));
    CHECK(nw.state == NW_OFF);
    CHECK(bbc_nw_update(&nw, &in, S(4), &ev) == 0);
}

static void test_boot_sequence(void)
{
    bbc_nw_t nw;
    bbc_nw_event_t ev;
    bbc_nw_input_t in;
    char text[160];

    bbc_nw_init(&nw, 0);
    bbc_nw_set_enabled(&nw, 1, S(1));

    in = input(0, 0, 0);
    CHECK(bbc_nw_update(&nw, &in, S(2), &ev) == 0);

    in = input(1, 0, 0);
    CHECK(bbc_nw_update(&nw, &in, S(2), &ev) == 1);
    CHECK(ev.from == NW_NO_DEVICE && ev.to == NW_LINK_DOWN);
    CHECK(bbc_nw_update(&nw, &in, S(3), &ev) == 0);

    in = input(1, 1, 0);
    in.speed_mbit = 1000;
    in.full_duplex = 1;
    CHECK(bbc_nw_update(&nw, &in, S(4), &ev) == 1);
    CHECK(ev.to == NW_WAIT_ADDRESS);
    bbc_nw_event_text(&nw, &ev, text, sizeof text);
    CHECK(strstr(text, "link up 1000 Mbit full duplex") != NULL);

    in = input(1, 1, 1);
    in.speed_mbit = 1000;
    in.full_duplex = 1;
    CHECK(bbc_nw_update(&nw, &in, S(15), &ev) == 1);
    CHECK(ev.to == NW_UP && !ev.recovered);
    CHECK(ev.elapsed_us == S(14));
    CHECK(nw.up_us == S(15));
    bbc_nw_event_text(&nw, &ev, text, sizeof text);
    CHECK(strstr(text, "network up: 192.168.0.16/24 gw 192.168.0.1 dns 192.168.0.1 lease 86400 s") != NULL);
    CHECK(strstr(text, "1000 Mbit full duplex, after 14 s") != NULL);
    CHECK(bbc_nw_update(&nw, &in, S(16), &ev) == 0);
    CHECK(nw.changes == 3);
}

static void test_loss_and_recovery(void)
{
    bbc_nw_t nw;
    bbc_nw_event_t ev;
    bbc_nw_input_t up = input(1, 1, 1), wait = input(1, 1, 0), down = input(1, 0, 0);
    char text[160];

    bbc_nw_init(&nw, 0);
    bbc_nw_set_enabled(&nw, 1, 0);
    bbc_nw_update(&nw, &up, S(5), &ev);
    CHECK(nw.state == NW_UP);

    /* Lease lost with the link still up. */
    CHECK(bbc_nw_update(&nw, &wait, S(100), &ev) == 1);
    CHECK(ev.from == NW_UP && ev.to == NW_WAIT_ADDRESS);
    CHECK(nw.recovering);
    bbc_nw_event_text(&nw, &ev, text, sizeof text);
    CHECK(strstr(text, "lease lost") != NULL);

    /* Link drops while waiting, then returns, then the address. */
    CHECK(bbc_nw_update(&nw, &down, S(110), &ev) == 1);
    CHECK(ev.to == NW_LINK_DOWN);
    CHECK(bbc_nw_update(&nw, &wait, S(112), &ev) == 1);
    CHECK(bbc_nw_update(&nw, &up, S(130), &ev) == 1);
    CHECK(ev.to == NW_UP && ev.recovered);
    CHECK(ev.elapsed_us == S(30));
    CHECK(!nw.recovering);
    CHECK(nw.up_us == S(5));
    bbc_nw_event_text(&nw, &ev, text, sizeof text);
    CHECK(strstr(text, "recovered after 30 s") != NULL);
    CHECK(strstr(text, "DHCP restart") == NULL);

    /* Link lost from up names the lost address. */
    CHECK(bbc_nw_update(&nw, &down, S(200), &ev) == 1);
    bbc_nw_event_text(&nw, &ev, text, sizeof text);
    CHECK(strstr(text, "link down, lost 192.168.0.16") != NULL);
}

static void test_text_unknowns(void)
{
    bbc_nw_t nw;
    bbc_nw_event_t ev;
    bbc_nw_input_t in = input(1, 1, 1);
    char text[160], status[80];

    memset(in.mask, 0, 4);
    memset(in.gateway, 0, 4);
    memset(in.dns, 0, 4);
    in.lease_s = BBC_NW_LEASE_INFINITE;
    bbc_nw_init(&nw, 0);
    bbc_nw_set_enabled(&nw, 1, 0);
    bbc_nw_update(&nw, &in, S(3), &ev);
    bbc_nw_event_text(&nw, &ev, text, sizeof text);
    CHECK(strcmp(text, "network up: 192.168.0.16 lease none, after 3 s") == 0);

    bbc_nw_event_text(&nw, &ev, text, 12);
    CHECK(strlen(text) == 11);

    bbc_nw_status_text(&nw, S(200), status, sizeof status);
    CHECK(strcmp(status, "up 3 min") == 0);
    bbc_nw_set_enabled(&nw, 0, S(201));
    bbc_nw_status_text(&nw, S(202), status, sizeof status);
    CHECK(strcmp(status, "network not used") == 0);
}

static void test_no_device_error(void)
{
    bbc_nw_t nw;
    bbc_nw_event_t ev;
    bbc_nw_input_t up = input(1, 1, 1), none = input(0, 0, 0);
    char text[160], status[80];

    bbc_nw_init(&nw, 0);
    bbc_nw_set_enabled(&nw, 1, 0);
    bbc_nw_set_error(&nw, "no Ethernet device");
    bbc_nw_status_text(&nw, S(7), status, sizeof status);
    CHECK(strcmp(status, "no network device, 7 s: no Ethernet device") == 0);

    bbc_nw_update(&nw, &none, S(2), &ev);
    bbc_nw_input_t down = input(1, 0, 0);
    bbc_nw_update(&nw, &down, S(3), &ev);
    bbc_nw_status_text(&nw, S(7), status, sizeof status);
    CHECK(strcmp(status, "no link, 4 s: no Ethernet device") == 0);
    bbc_nw_update(&nw, &up, S(8), &ev);
    CHECK(nw.last_error[0] == 0);
    CHECK(bbc_nw_update(&nw, &none, S(9), &ev) == 1);
    bbc_nw_event_text(&nw, &ev, text, sizeof text);
    CHECK(strcmp(text, "network device gone") == 0);
}

static void test_backoff(void)
{
    bbc_nw_t nw;
    bbc_nw_event_t ev;
    bbc_nw_input_t wait = input(1, 1, 0);
    unsigned a;
    uint64_t t, restarts[8];
    int n = 0, phys = 0;

    bbc_nw_init(&nw, 0);
    bbc_nw_set_enabled(&nw, 1, 0);
    bbc_nw_update(&nw, &wait, 0, &ev);
    CHECK(nw.state == NW_WAIT_ADDRESS);
    /* Nothing before the first restart; none while up. */
    CHECK((bbc_nw_next_action(&nw, S(7)) & NW_ACT_DHCP) == 0);
    for (t = S(8); t < S(200) && n < 8; t += S(1))
    {
        a = bbc_nw_next_action(&nw, t);
        if (a & NW_ACT_DHCP)
            restarts[n++] = t / S(1);
        if (a & NW_ACT_PHY)
            phys++;
    }
    /* 8, then +8, +16, then every 30. */
    CHECK(n == 8);
    CHECK(restarts[0] == 8 && restarts[1] == 16 && restarts[2] == 32);
    CHECK(restarts[3] == 62 && restarts[4] == 92 && restarts[5] == 122 && restarts[7] == 182);
    CHECK(phys == 1); /* the third restart only: renegotiating bounces the port */

    /* A bounce caused by the renegotiation does not earn another one. */
    {
        bbc_nw_input_t down = input(1, 0, 0);

        bbc_nw_update(&nw, &down, S(70), &ev);
        bbc_nw_update(&nw, &wait, S(72), &ev);
        phys = 0;
        for (t = S(72); t < S(400); t += S(1))
            if (bbc_nw_next_action(&nw, t) & NW_ACT_PHY)
                phys++;
        CHECK(phys == 0);
    }

    /* Frames arriving suppress the PHY nudge. */
    bbc_nw_init(&nw, 0);
    bbc_nw_set_enabled(&nw, 1, 0);
    wait.rx_frames = 5;
    bbc_nw_update(&nw, &wait, 0, &ev);
    phys = 0;
    for (t = S(8); t < S(100); t += S(1))
        if (bbc_nw_next_action(&nw, t) & NW_ACT_PHY)
            phys++;
    CHECK(phys == 0);

    /* A static address is never restarted. */
    bbc_nw_init(&nw, 0);
    bbc_nw_set_enabled(&nw, 1, 0);
    bbc_nw_set_dhcp(&nw, 0);
    wait.rx_frames = 0;
    bbc_nw_update(&nw, &wait, 0, &ev);
    for (t = S(8); t < S(100); t += S(1))
        CHECK((bbc_nw_next_action(&nw, t) & (NW_ACT_DHCP | NW_ACT_PHY)) == 0);
}

static void test_restart_count(void)
{
    bbc_nw_t nw;
    bbc_nw_event_t ev;
    bbc_nw_input_t wait = input(1, 1, 0), up = input(1, 1, 1);
    char text[200];

    bbc_nw_init(&nw, 0);
    bbc_nw_set_enabled(&nw, 1, 0);
    bbc_nw_update(&nw, &wait, 0, &ev);
    CHECK(bbc_nw_next_action(&nw, S(8)) & NW_ACT_DHCP);
    CHECK(bbc_nw_next_action(&nw, S(16)) & NW_ACT_DHCP);
    bbc_nw_update(&nw, &up, S(20), &ev);
    CHECK(ev.restarts == 2);
    bbc_nw_event_text(&nw, &ev, text, sizeof text);
    CHECK(strstr(text, "after 20 s and 2 DHCP restarts") != NULL);
}

static void test_waiting_log(void)
{
    bbc_nw_t nw;
    bbc_nw_event_t ev;
    bbc_nw_input_t down = input(1, 0, 0), up = input(1, 1, 1);
    uint64_t t;
    int logs = 0;
    char text[120];

    bbc_nw_init(&nw, 0);
    bbc_nw_set_enabled(&nw, 1, 0);
    bbc_nw_update(&nw, &down, 0, &ev);
    for (t = 0; t < S(60); t += S(1))
        if (bbc_nw_next_action(&nw, t) & NW_ACT_LOG)
            logs++;
    CHECK(logs == 5); /* 10 20 30 40 50 */
    logs = 0;
    for (t = S(60); t < S(180); t += S(1))
        if (bbc_nw_next_action(&nw, t) & NW_ACT_LOG)
            logs++;
    CHECK(logs == 4); /* 60 90 120 150 */
    bbc_nw_waiting_text(&nw, S(42), text, sizeof text);
    CHECK(strcmp(text, "network still waiting for a link, 42 s") == 0);

    /* After a loss the clock restarts from the loss. */
    bbc_nw_update(&nw, &up, S(180), &ev);
    CHECK(bbc_nw_next_action(&nw, S(500)) == 0);
    bbc_nw_update(&nw, &down, S(600), &ev);
    CHECK(nw.wait_from_us == S(600));
    CHECK((bbc_nw_next_action(&nw, S(609)) & NW_ACT_LOG) == 0);
    CHECK((bbc_nw_next_action(&nw, S(610)) & NW_ACT_LOG) != 0);
}

static void test_timeout_and_boot_wait(void)
{
    bbc_nw_t nw;
    bbc_nw_event_t ev;
    bbc_nw_input_t wait = input(1, 1, 0), up = input(1, 1, 1);
    char text[80];

    bbc_nw_init(&nw, 0);
    bbc_nw_set_enabled(&nw, 1, S(1));
    bbc_nw_set_timeout(&nw, S(20));
    bbc_nw_update(&nw, &wait, S(2), &ev);
    CHECK(!bbc_nw_timeout_due(&nw, S(20)));
    CHECK(bbc_nw_timeout_due(&nw, S(21)));
    CHECK(!bbc_nw_timeout_due(&nw, S(30))); /* only once */

    CHECK(bbc_nw_boot_wait(&nw, S(8), S(20), 0, text, sizeof text) == NW_BOOT_CONTINUE);
    CHECK(strcmp(text, "Waiting for the network, 7 s") == 0);
    CHECK(bbc_nw_boot_wait(&nw, S(8), S(20), 1, text, sizeof text) == NW_BOOT_SKIPPED);
    CHECK(bbc_nw_boot_wait(&nw, S(21), S(20), 0, text, sizeof text) == NW_BOOT_TIMEOUT);
    bbc_nw_boot_text(&nw, NW_BOOT_TIMEOUT, S(20), text, sizeof text);
    CHECK(strcmp(text, "Network not up after 20 s, starting anyway") == 0);
    bbc_nw_boot_text(&nw, NW_BOOT_SKIPPED, S(20), text, sizeof text);
    CHECK(strcmp(text, "Network wait skipped") == 0);

    /* A device that cannot start ends the wait at once. */
    {
        bbc_nw_t dead;

        bbc_nw_init(&dead, 0);
        bbc_nw_set_enabled(&dead, 1, 0);
        CHECK(bbc_nw_boot_wait(&dead, S(1), S(20), 0, text, sizeof text) == NW_BOOT_CONTINUE);
        bbc_nw_set_failed(&dead, "Wi-Fi: no firmware on the card");
        CHECK(bbc_nw_boot_wait(&dead, S(1), S(20), 0, text, sizeof text) == NW_BOOT_FAILED);
        bbc_nw_boot_text(&dead, NW_BOOT_FAILED, S(20), text, sizeof text);
        CHECK(strcmp(text, "Network unavailable: Wi-Fi: no firmware on the card, starting anyway") == 0);
    }

    /* Up wins over a key press and over the limit. */
    bbc_nw_update(&nw, &up, S(25), &ev);
    CHECK(bbc_nw_boot_wait(&nw, S(25), S(20), 1, text, sizeof text) == NW_BOOT_UP);

    /* The timeout is reported again after a later loss. */
    bbc_nw_update(&nw, &wait, S(100), &ev);
    CHECK(!bbc_nw_timeout_due(&nw, S(119)));
    CHECK(bbc_nw_timeout_due(&nw, S(121)));
}

int main(void)
{
    test_off();
    test_boot_sequence();
    test_loss_and_recovery();
    test_text_unknowns();
    test_no_device_error();
    test_backoff();
    test_restart_count();
    test_waiting_log();
    test_timeout_and_boot_wait();
    if (failures)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("netwatch: all tests passed\n");
    return 0;
}

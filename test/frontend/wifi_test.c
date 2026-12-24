/* Unit tests for the link choice, the supplicant configuration test and
 * the network line of the menu. */
#include "bbc_wifi.h"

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

static int parse(const char *text, bbc_wifi_conf_t *c)
{
    return bbc_wifi_parse_conf(text, strlen(text), c);
}

static void test_parse(void)
{
    bbc_wifi_conf_t c;

    CHECK(parse("country=GB\nnetwork={\n\tssid=686f6d65\n\tpsk=00\n}\n", &c) == 1);
    CHECK(c.has_ssid == 1 && strcmp(c.country, "GB") == 0);
    CHECK(parse("country=GB\r\nnetwork={\r\n  ssid = \"home\"\r\n}\r\n", &c) == 1);
    CHECK(parse("network={\nssid=\"home\"\n}\n", &c) == 0 && c.has_ssid == 1);
    CHECK(parse("country=GB\n", &c) == 0 && c.has_ssid == 0);
    CHECK(parse("country=GBR\nssid=61\n", &c) == 0);
    CHECK(parse("country=G\nssid=61\n", &c) == 0);
    CHECK(parse("country=US\nssid=\n", &c) == 0);
    CHECK(parse("country=US\nscan_ssid=1\n", &c) == 0 && c.has_ssid == 0);
    CHECK(parse("# ssid=61\ncountry=US\n", &c) == 0);
    CHECK(parse("country=US\nssid=61", &c) == 1);
    CHECK(parse("", &c) == 0);
}

static void test_choose(void)
{
    CHECK(bbc_wifi_choose(BBC_LINK_AUTO, 1, 1) == BBC_LINK_WIFI);
    CHECK(bbc_wifi_choose(BBC_LINK_AUTO, 0, 1) == BBC_LINK_ETHERNET);
    CHECK(bbc_wifi_choose(BBC_LINK_AUTO, 1, 0) == BBC_LINK_ETHERNET);
    CHECK(bbc_wifi_choose(BBC_LINK_ETHERNET, 1, 1) == BBC_LINK_ETHERNET);
    CHECK(bbc_wifi_choose(BBC_LINK_WIFI, 0, 0) == BBC_LINK_WIFI);
}

static void test_describe(void)
{
    char line[80];
    static const bbc_net_state_t states[] = {
        BBC_NET_STARTING, BBC_NET_ETHERNET_WAITING, BBC_NET_WIFI_NO_NETWORK,
        BBC_NET_WIFI_NO_FIRMWARE, BBC_NET_WIFI_NO_DEVICE,
        BBC_NET_WIFI_CONNECTING, BBC_NET_WIFI_ADDRESS,
        BBC_NET_WIFI_NOT_BUILT, BBC_NET_UP};

    bbc_net_describe(line, sizeof(line), BBC_LINK_WIFI, BBC_NET_UP,
                     "192.168.1.5", 5900, 0);
    CHECK(strcmp(line, "Wi-Fi 192.168.1.5:5900") == 0);
    bbc_net_describe(line, sizeof(line), BBC_LINK_ETHERNET, BBC_NET_UP,
                     "10.0.0.2", 5900, 1);
    CHECK(strcmp(line, "Ethernet 10.0.0.2:5900, viewer connected") == 0);
    bbc_net_describe(line, sizeof(line), BBC_LINK_WIFI, BBC_NET_WIFI_ADDRESS,
                     NULL, 5900, 0);
    CHECK(strcmp(line, "Wi-Fi, getting an address") == 0);
    bbc_net_describe(line, sizeof(line), BBC_LINK_ETHERNET,
                     BBC_NET_ETHERNET_WAITING, NULL, 5900, 0);
    CHECK(strcmp(line, "Ethernet, waiting for the network") == 0);
    bbc_net_describe(line, sizeof(line), BBC_LINK_WIFI, BBC_NET_WIFI_NOT_BUILT,
                     NULL, 5900, 0);
    CHECK(strcmp(line, "Wi-Fi: not in this build") == 0);
    for (size_t i = 0; i < sizeof(states) / sizeof(states[0]); i++)
    {
        bbc_net_describe(line, sizeof(line), BBC_LINK_WIFI, states[i],
                         "255.255.255.255", 5900, 1);
        CHECK(strlen(line) > 0 && strlen(line) <= 51);
    }
}

static void test_marker(void)
{
#ifdef BBC_WIFI
    CHECK(bbc_wifi_driver_built() == 1);
    CHECK(strcmp(bbc_wifi_driver_line(),
                 "network: Wi-Fi driver built in") == 0);
#else
    CHECK(bbc_wifi_driver_built() == 0);
    CHECK(strcmp(bbc_wifi_driver_line(),
                 "network: Wi-Fi driver not built in") == 0);
#endif
}

int main(void)
{
    test_marker();
    test_parse();
    test_choose();
    test_describe();
    if (failures != 0)
    {
        printf("wifi: %d failures\n", failures);
        return 1;
    }
    printf("wifi: all tests passed\n");
    return 0;
}

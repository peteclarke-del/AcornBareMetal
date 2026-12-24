#ifndef BBC_WIFI_H
#define BBC_WIFI_H

/* The choice between Wi-Fi and Ethernet for the remote display, the
 * supplicant configuration test and the text the menu shows. Pure
 * functions; the platform layer does the I/O. */

#include <stddef.h>

#include "bbc_config.h"

#define BBC_WIFI_CONF_FILE "config/wpa_supplicant.conf"
#define BBC_WIFI_FIRMWARE_DIR "firmware"

/* What a supplicant configuration holds that decides whether a network is
 * set up: an ssid and a two-letter country. */
typedef struct
{
    int has_ssid;
    char country[3];
} bbc_wifi_conf_t;

/* Read the settings from the text of config/wpa_supplicant.conf. Returns 1
 * when a network is configured (ssid and country), else 0. */
int bbc_wifi_parse_conf(const char *text, size_t len, bbc_wifi_conf_t *out);

/* The link to use. Auto picks Wi-Fi only when a network is configured and
 * the Wi-Fi device came up; an explicit setting is kept as given. */
bbc_link_t bbc_wifi_choose(bbc_link_t setting, int configured, int device_up);

/* Where the network start-up has got to. */
typedef enum
{
    BBC_NET_STARTING,
    BBC_NET_ETHERNET_WAITING,
    BBC_NET_WIFI_NO_NETWORK,
    BBC_NET_WIFI_NO_FIRMWARE,
    BBC_NET_WIFI_NO_DEVICE,
    BBC_NET_WIFI_CONNECTING,
    BBC_NET_WIFI_ADDRESS,
    BBC_NET_WIFI_NOT_BUILT,
    BBC_NET_UP
} bbc_net_state_t;

/* One line for the menu, at most 51 characters: the link in use and its
 * address and port when up, else its state. ip is the dotted quad and is
 * used only when up. link is the link in use; for the states before the
 * choice it may be BBC_LINK_AUTO. */
void bbc_net_describe(char *out, size_t cap, bbc_link_t link,
                      bbc_net_state_t state, const char *ip, unsigned port,
                      int viewer);

/* Whether this build includes Circle's Wi-Fi driver. The answer comes from a
 * marker string in the image, "ACORN-WIFI-DRIVER:IN" or ":OUT", which
 * tools/make_card.py and tools/check_wifi_driver.py read. */
int bbc_wifi_driver_built(void);

/* The boot log line that says whether the driver is built in. */
const char *bbc_wifi_driver_line(void);

#endif

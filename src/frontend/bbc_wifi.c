#include "bbc_wifi.h"

#include "format.h"

#include <string.h>

static const char *skip_blanks(const char *p, const char *end)
{
    while (p < end && (*p == ' ' || *p == '\t'))
    {
        p++;
    }
    return p;
}

/* True when the line, after blanks, starts with key and '=' follows. The
 * value start is returned in *value, up to end of line. */
static int key_value(const char *line, const char *end, const char *key,
                     const char **value)
{
    size_t len = strlen(key);
    const char *p = skip_blanks(line, end);

    if ((size_t)(end - p) <= len || memcmp(p, key, len) != 0)
    {
        return 0;
    }
    p = skip_blanks(p + len, end);
    if (p >= end || *p != '=')
    {
        return 0;
    }
    *value = skip_blanks(p + 1, end);
    return 1;
}

int bbc_wifi_parse_conf(const char *text, size_t len, bbc_wifi_conf_t *out)
{
    const char *p = text;
    const char *end = text + len;

    memset(out, 0, sizeof(*out));
    while (p < end)
    {
        const char *eol = p;
        const char *line_end;
        const char *value;

        while (eol < end && *eol != '\n')
        {
            eol++;
        }
        line_end = eol;
        while (line_end > p && (line_end[-1] == '\r' || line_end[-1] == ' ' ||
                                line_end[-1] == '\t'))
        {
            line_end--;
        }
        if (key_value(p, line_end, "ssid", &value) && value < line_end)
        {
            out->has_ssid = 1;
        }
        else if (key_value(p, line_end, "country", &value) &&
                 line_end - value == 2)
        {
            out->country[0] = value[0];
            out->country[1] = value[1];
        }
        p = eol < end ? eol + 1 : end;
    }
    return out->has_ssid && out->country[0] != '\0';
}

bbc_link_t bbc_wifi_choose(bbc_link_t setting, int configured, int device_up)
{
    if (setting != BBC_LINK_AUTO)
    {
        return setting;
    }
    return configured && device_up ? BBC_LINK_WIFI : BBC_LINK_ETHERNET;
}

void bbc_net_describe(char *out, size_t cap, bbc_link_t link,
                      bbc_net_state_t state, const char *ip, unsigned port,
                      int viewer)
{
    const char *name = link == BBC_LINK_WIFI ? "Wi-Fi" : "Ethernet";

    switch (state)
    {
    case BBC_NET_STARTING:
        bbc_snprintf(out, cap, "%s", "starting the network");
        break;
    case BBC_NET_ETHERNET_WAITING:
        bbc_snprintf(out, cap, "%s", "Ethernet, waiting for the network");
        break;
    case BBC_NET_WIFI_NO_NETWORK:
        bbc_snprintf(out, cap, "%s", "Wi-Fi: no network configured");
        break;
    case BBC_NET_WIFI_NO_FIRMWARE:
        bbc_snprintf(out, cap, "%s", "Wi-Fi: no firmware on the card");
        break;
    case BBC_NET_WIFI_NO_DEVICE:
        bbc_snprintf(out, cap, "%s", "Wi-Fi: no network device");
        break;
    case BBC_NET_WIFI_CONNECTING:
        bbc_snprintf(out, cap, "%s", "Wi-Fi, connecting");
        break;
    case BBC_NET_WIFI_ADDRESS:
        bbc_snprintf(out, cap, "%s", "Wi-Fi, getting an address");
        break;
    case BBC_NET_WIFI_NOT_BUILT:
        bbc_snprintf(out, cap, "%s", "Wi-Fi: not in this build");
        break;
    case BBC_NET_UP:
        bbc_snprintf(out, cap, "%s %s:%u%s", name, ip != NULL ? ip : "?", port,
                 viewer ? ", viewer connected" : "");
        break;
    }
}

#ifdef BBC_WIFI
#define DRIVER_STATE "IN"
#else
#define DRIVER_STATE "OUT"
#endif

__attribute__((used)) const char bbc_wifi_marker[] =
    "ACORN-WIFI-DRIVER:" DRIVER_STATE;

int bbc_wifi_driver_built(void)
{
    return bbc_wifi_marker[sizeof("ACORN-WIFI-DRIVER:") - 1] == 'I';
}

const char *bbc_wifi_driver_line(void)
{
    return bbc_wifi_driver_built() ? "network: Wi-Fi driver built in"
                                   : "network: Wi-Fi driver not built in";
}

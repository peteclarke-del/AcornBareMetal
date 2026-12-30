#ifndef BBC_CIRCLE_REMOTE_H
#define BBC_CIRCLE_REMOTE_H

/* The remote display: a VNC server on TCP port 5900 that shows the canvas
 * and passes the viewer's keys back. It runs as a scheduler task beside the
 * live loop, which must yield while it waits for the next field. The
 * network starts the first time the display is switched on and stays up. */

#include <stddef.h>
#include <stdint.h>

#define BBC_REMOTE_PORT 5900u

struct bbc_remote_settings {
    const uint8_t *ip; /* NULL for DHCP, else ip, netmask, gateway, dns */
    const uint8_t *netmask;
    const uint8_t *gateway;
    const uint8_t *dns;
    const char *hostname;
    const char *password; /* empty for none */
    int link;             /* a bbc_link_t: auto, Ethernet or Wi-Fi */
};

class CNetSubSystem;

/* Called once, from the network task, when the link is up. */
typedef void (*bbc_net_ready_fn)(void);

/* Brings the network up the first time anything asks, then calls ready (at
 * once when it is already up). Settings from the first call are used. */
void bbc_net_require(const bbc_remote_settings &settings,
                     bbc_net_ready_fn ready);

/* The running network, or NULL until the link is up. */
CNetSubSystem *bbc_net_subsystem(void);
const char *bbc_net_hostname(void);

/* Publish a service over mDNS, retrying while the publisher starts. Logs
 * once if it cannot, and once more if the name had to change. */
void bbc_net_publish(const char *service, uint16_t port);

/* Send every published service again, after the address is held again. */
void bbc_net_announce(void);

/* Random bytes from the hardware generator. */
void bbc_net_random(uint8_t *out, size_t len);

/* Switch the server on or off. Off drops the viewer and refuses new ones.
 * The first time it is switched on, a task brings the network up (and the
 * Wi-Fi chip when that is the link), so nothing here waits for it. The
 * canvas and palette stay owned by the caller and are read by the task
 * between fields. */
void bbc_remote_enable(const bbc_remote_settings &settings, int on,
                       const uint8_t *canvas, unsigned width, unsigned height,
                       const uint32_t *palette);

/* A viewer is connected and being served, so the canvas should be kept up
 * to date. */
int bbc_remote_serving(void);

/* The canvas has changed. */
void bbc_remote_frame(void);

/* Non-zero when the viewer has taken the last frame and could use another.
 * Building the canvas while it is zero only burns the emulation core. */
int bbc_remote_wants_frame(void);

/* Events from the viewer, oldest first. A key event with keysym 0 and
 * down 0 means the viewer went away, so held keys should be released. */
int bbc_remote_take_key(uint32_t *keysym, int *down);

/* The viewer's mouse: the counts it has moved since the last call, and the
 * button mask (bit 0 left, 1 middle, 2 right; 0 once the viewer has gone). */
unsigned bbc_remote_take_pointer(int *dx, int *dy);

/* Queue the viewer's clipboard, as it last sent it, to be typed. The
 * clipboard is forgotten when the viewer goes. Returns 0 if it is empty. */
int bbc_remote_paste(void);

/* Text queued by bbc_remote_paste(), Latin-1. Returns the length copied. */
size_t bbc_remote_take_text(char *out, size_t cap);

/* One line for the menu: the link in use with the address and port, or
 * what it waits for. */
void bbc_remote_describe(char *out, size_t cap);

#endif

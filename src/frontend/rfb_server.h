#ifndef RFB_SERVER_H
#define RFB_SERVER_H

/* RFB (VNC) server protocol for one client, independent of sockets.
 *
 * The caller owns the connection: it passes received bytes to
 * rfb_server_receive, sends what rfb_server_pending returns and reports it
 * with rfb_server_sent. The screen is a canvas of palette indices, one byte
 * a pixel, with up to RFB_PALETTE colours given as 0xRRGGBB. Updates follow
 * the client's requests and carry only the 16 by 16 tiles that changed,
 * converted to the client's pixel format and sent Hextile or Raw. */

#include <stddef.h>
#include <stdint.h>

#define RFB_PALETTE 16
#define RFB_PASSWORD_MAX 8

typedef void (*rfb_key_fn)(void *context, uint32_t keysym, int down);
/* Pointer events: the RFB button mask (bit 0 left, 1 middle, 2 right) and the
 * position in picture pixels. */
typedef void (*rfb_pointer_fn)(void *context, unsigned buttons, unsigned x,
                               unsigned y);
typedef void (*rfb_text_fn)(void *context, const char *text, size_t len);

typedef struct rfb_server rfb_server_t;

/* NULL when out of memory. name is the desktop name shown by viewers. */
rfb_server_t *rfb_server_create(unsigned width, unsigned height,
                                const char *name);
void rfb_server_destroy(rfb_server_t *server);

/* An empty or NULL password offers no authentication; otherwise VNC
 * authentication with the first RFB_PASSWORD_MAX characters. */
void rfb_server_set_password(rfb_server_t *server, const char *password);

/* Where VNC authentication challenges come from. Without one they come
 * from a generator seeded by the connection count, which a listener could
 * predict; a platform with a hardware random source should supply it. */
typedef void (*rfb_random_fn)(void *context, uint8_t *out, size_t len);
void rfb_server_set_random(rfb_server_t *server, rfb_random_fn fill,
                           void *context);

/* Key events carry X11 keysyms. The viewer's clipboard arrives as Latin-1
 * through the text handler, whole, each time the viewer sends it. */
void rfb_server_set_handlers(rfb_server_t *server, rfb_key_fn key,
                             rfb_text_fn text, void *context);

/* The handler for pointer events, called with the context set above. */
void rfb_server_set_pointer(rfb_server_t *server, rfb_pointer_fn pointer);

/* A new client has connected: drop any previous state and queue the
 * server's protocol version. */
void rfb_server_connect(rfb_server_t *server);

/* Bytes from the client. 0 to carry on, -1 when the connection should be
 * closed once the pending output has gone (failed authentication, bad
 * message). */
int rfb_server_receive(rfb_server_t *server, const uint8_t *data,
                       size_t len);

/* Offer the current screen. When the client is waiting for an update and
 * no output is pending, queues one with the tiles that differ from what
 * the client last received (the whole screen when asked for, or when the
 * palette changed) and returns 1; otherwise 0. */
int rfb_server_update(rfb_server_t *server, const uint8_t *canvas,
                      const uint32_t palette[RFB_PALETTE]);

/* Output waiting to be sent, and how much of it has gone. */
size_t rfb_server_pending(const rfb_server_t *server, const uint8_t **data);
void rfb_server_sent(rfb_server_t *server, size_t len);

/* 1 once the handshake has finished and the client is being served. */
int rfb_server_ready(const rfb_server_t *server);

/* 1 once the client has passed the security step (any password accepted). */
int rfb_server_authenticated(const rfb_server_t *server);

/* Wrong passwords the client has sent since it connected. */
unsigned rfb_server_auth_failures(const rfb_server_t *server);

#endif

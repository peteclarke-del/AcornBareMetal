/* Serves a synthetic canvas over RFB on 127.0.0.1 for one client, for the
 * client tests. Usage: rfb_host_server PORT [PASSWORD]. Key events fill the
 * canvas with the colour keysym % 16; pasted text is echoed to standard
 * output. The server exits when the client goes away. */
#include "rfb_server.h"

#include <arpa/inet.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define W 100
#define H 70

static uint8_t canvas[W * H];
static uint32_t palette[RFB_PALETTE];

static void fill(unsigned colour)
{
    memset(canvas, (int)colour, sizeof canvas);
}

static void on_key(void *context, uint32_t keysym, int down)
{
    (void)context;
    if (down) {
        fill(keysym % RFB_PALETTE);
    }
}

static void on_text(void *context, const char *text, size_t len)
{
    (void)context;
    printf("text:%.*s\n", (int)len, text);
    fflush(stdout);
}

static int send_all(int fd, const uint8_t *data, size_t len)
{
    while (len > 0) {
        ssize_t n = write(fd, data, len);

        if (n <= 0) {
            return -1;
        }
        data += n;
        len -= (size_t)n;
    }
    return 0;
}

static int flush_output(rfb_server_t *server, int fd)
{
    const uint8_t *data;
    size_t n = rfb_server_pending(server, &data);

    if (n == 0) {
        return 0;
    }
    if (send_all(fd, data, n) < 0) {
        return -1;
    }
    rfb_server_sent(server, n);
    return 0;
}

int main(int argc, char **argv)
{
    rfb_server_t *server;
    struct sockaddr_in addr;
    int listener, client, one = 1, closing = 0, i;

    if (argc < 2) {
        fprintf(stderr, "usage: %s PORT [PASSWORD]\n", argv[0]);
        return 2;
    }
    for (i = 0; i < RFB_PALETTE; i++) {
        palette[i] = ((uint32_t)(i * 17) << 16) |
                     ((uint32_t)(255 - i * 17) << 8) | (uint32_t)(i * 8);
    }
    for (i = 0; i < W * H; i++) {
        canvas[i] = (uint8_t)(((i % W) / 20 + (i / W) / 10) % RFB_PALETTE);
    }
    server = rfb_server_create(W, H, "host test");
    if (!server) {
        return 1;
    }
    if (argc > 2) {
        rfb_server_set_password(server, argv[2]);
    }
    rfb_server_set_handlers(server, on_key, on_text, NULL);

    listener = socket(AF_INET, SOCK_STREAM, 0);
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons((uint16_t)atoi(argv[1]));
    if (bind(listener, (struct sockaddr *)&addr, sizeof addr) < 0 ||
        listen(listener, 1) < 0) {
        perror("listen");
        return 1;
    }
    client = accept(listener, NULL, NULL);
    close(listener);
    if (client < 0) {
        return 1;
    }
    rfb_server_connect(server);
    while (!closing) {
        struct pollfd pfd = { client, POLLIN, 0 };
        uint8_t buf[512];

        if (flush_output(server, client) < 0) {
            break;
        }
        if (poll(&pfd, 1, 20) > 0) {
            ssize_t n = read(client, buf, sizeof buf);

            if (n <= 0) {
                break;
            }
            if (rfb_server_receive(server, buf, (size_t)n) < 0) {
                closing = 1;
            }
        }
        if (!closing) {
            rfb_server_update(server, canvas, palette);
        }
    }
    flush_output(server, client);
    close(client);
    rfb_server_destroy(server);
    return 0;
}

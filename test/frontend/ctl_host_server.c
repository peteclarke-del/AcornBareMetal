/* Serves a synthetic machine over the control protocol on 127.0.0.1, for the
 * protocol tests: the same ctl_proto.c as the firmware, with its operations
 * filled from an acorn_machine. The ROM is a small loop that counts into &70.
 * Usage: ctl_host_server PORT ROOT [--electron] [--password PW] [--os FILE]
 * [--rom SLOT:FILE] [--speed N] [--mouse]. --os and --rom load real ROM images in place of
 * the loop and run N fields for each 20 ms. ROOT is the
 * directory standing in for the card. The server runs until it is killed. */
#include "acorn_machine.h"
#include "ctl_bmp.h"
#include "ctl_config.h"
#include "ctl_host_card.h"
#include "ctl_host_media.h"
#include "ctl_proto.h"
#include "ctl_session.h"

#include <arpa/inet.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#define MAX_CLIENTS 4
#define FIELD_MS 20

typedef struct
{
    int fd;
    ctl_proto_t proto;
    uint8_t pending[1024]; /* received but not yet consumed */
    size_t pending_len;
} client_t;

static acorn_machine_t *machine;
static ctl_session_t session;
static const char *root;
static const char *password;
static int is_electron;
static client_t clients[MAX_CLIENTS];
static const char *os_path;
static const char *rom_args[16];
static int rom_count;
static int speed = 1;
static int firmware;
static int mouse;

static size_t read_file(const char *path, uint8_t *buf, size_t cap)
{
    FILE *f = fopen(path, "rb");
    size_t n;

    if (f == NULL)
    {
        perror(path);
        exit(1);
    }
    n = fread(buf, 1, cap, f);
    fclose(f);
    return n;
}

/* Real images: the OS, then each sideways ROM as SLOT:FILE. */
static void load_images(void)
{
    static uint8_t image[0x8000];
    int i;

    acorn_machine_load_system_rom(machine, image,
                                  read_file(os_path, image, sizeof image));
    for (i = 0; i < rom_count; i++)
    {
        int slot = atoi(rom_args[i]);
        const char *colon = strchr(rom_args[i], ':');
        size_t n;

        if (colon == NULL)
        {
            exit(2);
        }
        n = read_file(colon + 1, image, sizeof image);
        acorn_machine_set_slot_rom(machine, slot, image, n);
    }
    acorn_machine_reset(machine, BBC_MACHINE_RESET_COLD);
}

/* OS: LDX #0; loop: INX; STX &70; LDA &70; JMP loop. */
static void load_rom(void)
{
    static const uint8_t code[] = {0xA2, 0x00, 0xE8, 0x86, 0x70,
                                   0xA5, 0x70, 0x4C, 0x02, 0xC0};
    static uint8_t rom[0x4000];

    memset(rom, 0xEA, sizeof rom);
    memcpy(rom, code, sizeof code);
    rom[0x3FFA] = 0x00;
    rom[0x3FFB] = 0xC1;
    rom[0x3FFC] = 0x00;
    rom[0x3FFD] = 0xC0;
    rom[0x3FFE] = 0x00;
    rom[0x3FFF] = 0xC1;
    rom[0x100] = 0x40;
    acorn_machine_load_system_rom(machine, rom, sizeof rom);
    acorn_machine_reset(machine, BBC_MACHINE_RESET_COLD);
}

/* A card path under the root, or NULL for one that leaves it. */
static int card_path(const char *path, char *out, size_t cap)
{
    if (strstr(path, "..") != NULL)
    {
        return -1;
    }
    return snprintf(out, cap, "%s/%s", root, path[0] == '/' ? path + 1 : path) <
                   (int)cap
               ? 0
               : -1;
}

/* Settings: the parser and key checks are the real ones; there is no menu,
 * so a change only edits the held configuration and apply does nothing. */
static bbc_config_t host_config;
static int host_config_ready;

static bbc_config_t *edit_config(void)
{
    if (!host_config_ready)
    {
        bbc_config_defaults(&host_config);
        host_config_ready = 1;
    }
    return &host_config;
}

static int op_config_get(void *user, const char *key, char *out, size_t cap)
{
    (void)user;
    return ctl_config_get(edit_config(), key, out, cap) == 0 ? 0 : CTL_E_ARG;
}

static int op_config_set(void *user, const char *key, const char *value,
                         char *why, size_t cap)
{
    bbc_menu_action_t action;
    int drive;
    int r = ctl_config_set(edit_config(), key, value, &action, &drive, why, cap);

    (void)user;
    if (r != 0)
    {
        if (r == -1 || why[0] == '\0')
        {
            snprintf(why, cap, r == -1 ? "no such setting" : "bad value");
        }
        return CTL_E_ARG;
    }
    return 0;
}

static int op_config_apply(void *user, char *why, size_t cap)
{
    (void)user;
    (void)why;
    (void)cap;
    return 0;
}

static int op_config_list(void *user, ctl_describe_emit_t emit, void *ctx)
{
    (void)user;
    ctl_config_list(edit_config(), emit, ctx);
    return 0;
}

static const ctl_config_ops_t config_ops = {.get = op_config_get,
                                            .set = op_config_set,
                                            .apply = op_config_apply,
                                            .list = op_config_list};

static bbc_frame_t screen_frame;
static int screen_held;

static int op_screen_begin(void *user, ctl_screen_t which, unsigned slot,
                           unsigned *w, unsigned *h)
{
    (void)user;
    if (slot != 0)
    {
        return CTL_E_UNSUPPORTED;
    }
    if (which != CTL_SCREEN_FRAME)
    {
        return CTL_E_UNSUPPORTED;
    }
    if (screen_held != 0)
    {
        return CTL_E_BUSY;
    }
    acorn_machine_render(machine, &screen_frame);
    screen_held = 1;
    *w = screen_frame.width;
    *h = ctl_bmp_height(&screen_frame);
    return 0;
}

static void op_screen_row(void *user, unsigned slot, unsigned y, uint8_t *rgb)
{
    (void)user;
    (void)slot;
    ctl_bmp_rgb_row(&screen_frame, y, rgb);
}

static void op_screen_end(void *user, unsigned slot)
{
    (void)user;
    (void)slot;
    screen_held = 0;
}

static const ctl_screen_ops_t screen_ops = {op_screen_begin, op_screen_row,
                                            op_screen_end, NULL};

static int op_shot(void *user, const char *path)
{
    static bbc_frame_t frame;
    char full[512];
    uint8_t header[CTL_BMP_HEADER_SIZE];
    uint8_t row[BBC_VIDEO_MAX_WIDTH + 4];
    FILE *f;

    (void)user;
    if (card_path(path, full, sizeof full) != 0)
    {
        return CTL_E_REFUSED;
    }
    acorn_machine_render(machine, &frame);
    f = fopen(full, "wb");
    if (f == NULL)
    {
        return CTL_E_CARD;
    }
    ctl_bmp_header(&frame, header);
    fwrite(header, 1, sizeof header, f);
    for (unsigned y = ctl_bmp_height(&frame); y > 0; y--)
    {
        ctl_bmp_row(&frame, y - 1, row);
        fwrite(row, 1, ctl_bmp_row_size(&frame), f);
    }
    fclose(f);
    return 0;
}

static uint32_t op_now_ms(void *user)
{
    struct timespec t;

    (void)user;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)(t.tv_sec * 1000 + t.tv_nsec / 1000000);
}

static ctl_ops_t ops;

static int send_all(int fd, const uint8_t *data, size_t len)
{
    while (len > 0)
    {
        ssize_t n = write(fd, data, len);

        if (n < 0 && errno == EINTR)
        {
            continue;
        }
        if (n <= 0)
        {
            return -1;
        }
        data += n;
        len -= (size_t)n;
    }
    return 0;
}

/* --firmware: the card allows firmware files and reboot. A reboot closes
 * every connection and stops answering for a moment, as the board does. */
static ctl_card_ops_t card_ops;
static int reboot_requested;

static void host_reboot(void *user)
{
    (void)user;
    reboot_requested = 1;
}

static void drop(client_t *c)
{
    ctl_files_abort(&c->proto);
    ctl_hub_remove(&session.hub, &c->proto);
    close(c->fd);
    c->fd = -1;
}

/* Feed what has arrived and send what the protocol has to say. */
static void serve(client_t *c)
{
    for (;;)
    {
        size_t out_len;
        const uint8_t *out;
        size_t used = ctl_proto_receive(&c->proto, c->pending, c->pending_len);

        memmove(c->pending, c->pending + used, c->pending_len - used);
        c->pending_len -= used;
        ctl_proto_pump(&c->proto);
        out = ctl_proto_pending(&c->proto, &out_len);
        if (out_len == 0)
        {
            if (c->proto.xfer.kind == CTL_XFER_GET ||
                c->proto.xfer.kind == CTL_XFER_CRC)
            {
                continue;
            }
            break;
        }
        if (send_all(c->fd, out, out_len) != 0)
        {
            drop(c);
            return;
        }
        ctl_proto_sent(&c->proto, out_len);
        if (c->pending_len == 0 && !ctl_proto_transferring(&c->proto))
        {
            break;
        }
    }
    if (ctl_proto_done(&c->proto))
    {
        drop(c);
    }
}

static void log_line(const char *line)
{
    fprintf(stderr, "%s\n", line);
}

int main(int argc, char **argv)
{
    struct sockaddr_in addr;
    int listener;
    int one = 1;
    struct timespec last;

    if (argc < 3)
    {
        fprintf(stderr, "usage: %s PORT ROOT [--electron] [--password PW]\n",
                argv[0]);
        return 2;
    }
    root = argv[2];
    for (int i = 3; i < argc; i++)
    {
        if (strcmp(argv[i], "--electron") == 0)
        {
            is_electron = 1;
        }
        else if (strcmp(argv[i], "--os") == 0 && i + 1 < argc)
        {
            os_path = argv[++i];
        }
        else if (strcmp(argv[i], "--rom") == 0 && i + 1 < argc && rom_count < 16)
        {
            rom_args[rom_count++] = argv[++i];
        }
        else if (strcmp(argv[i], "--speed") == 0 && i + 1 < argc)
        {
            speed = atoi(argv[++i]);
        }
        else if (strcmp(argv[i], "--mouse") == 0)
        {
            mouse = 1;
        }
        else if (strcmp(argv[i], "--firmware") == 0)
        {
            firmware = 1;
        }
        else if (strcmp(argv[i], "--password") == 0 && i + 1 < argc)
        {
            password = argv[++i];
        }
    }
    machine = acorn_machine_create(is_electron ? ACORN_ELECTRON : ACORN_BBC);
    ctl_session_init(&session, "host", "debug,basic,media,hw,wcond,profile");
    ctl_session_fill_ops(&ops);
    ops.now_ms = op_now_ms;
    ops.shot = op_shot;
    ops.screen = &screen_ops;
    ops.config = &config_ops;
    ctl_host_card_root(root);
    ctl_recover_old(&ctl_host_card, NULL, log_line);
    card_ops = ctl_host_card;
    if (firmware)
    {
        card_ops.firmware_ok = 1;
        card_ops.reboot = host_reboot;
    }
    ops.card = &card_ops;
    ops.media = &ctl_host_media;
    ctl_session_set_machine(&session, machine, is_electron ? "electron" : "modelb");
    if (mouse && acorn_machine_set_mouse(machine, 1) != 0)
    {
        fprintf(stderr, "no user port for a mouse\n");
        return 2;
    }
    if (os_path != NULL)
    {
        load_images();
    }
    else
    {
        load_rom();
    }
    for (int i = 0; i < MAX_CLIENTS; i++)
    {
        clients[i].fd = -1;
    }
    listener = socket(AF_INET, SOCK_STREAM, 0);
    setsockopt(listener, SOL_SOCKET, SO_REUSEADDR, &one, sizeof one);
    memset(&addr, 0, sizeof addr);
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = htons((uint16_t)atoi(argv[1]));
    if (bind(listener, (struct sockaddr *)&addr, sizeof addr) < 0 ||
        listen(listener, 4) < 0)
    {
        perror("listen");
        return 1;
    }
    clock_gettime(CLOCK_MONOTONIC, &last);
    for (;;)
    {
        struct pollfd pfd[MAX_CLIENTS + 1];
        struct timespec now;
        long elapsed;

        pfd[0] = (struct pollfd){listener, POLLIN, 0};
        for (int i = 0; i < MAX_CLIENTS; i++)
        {
            pfd[i + 1] = (struct pollfd){clients[i].fd, POLLIN, 0};
        }
        poll(pfd, MAX_CLIENTS + 1, FIELD_MS / 2);
        if ((pfd[0].revents & POLLIN) != 0)
        {
            int fd = accept(listener, NULL, NULL);

            for (int i = 0; fd >= 0 && i < MAX_CLIENTS; i++)
            {
                if (clients[i].fd < 0)
                {
                    clients[i].fd = fd;
                    clients[i].pending_len = 0;
                    ctl_proto_init(&clients[i].proto, &ops, &session,
                                   password != NULL,
                                   "00112233445566778899aabbccddeeff");
                    ctl_proto_set_password(&clients[i].proto, password);
                    ctl_hub_add(&session.hub, &clients[i].proto);
                    fd = -1;
                }
            }
            if (fd >= 0)
            {
                close(fd);
            }
        }
        for (int i = 0; i < MAX_CLIENTS; i++)
        {
            client_t *c = &clients[i];

            if (c->fd < 0)
            {
                continue;
            }
            if ((pfd[i + 1].revents & (POLLIN | POLLHUP)) != 0 &&
                c->pending_len < sizeof c->pending)
            {
                ssize_t n = read(c->fd, c->pending + c->pending_len,
                                 sizeof c->pending - c->pending_len);

                if (n <= 0)
                {
                    drop(c);
                    continue;
                }
                c->pending_len += (size_t)n;
            }
            serve(c);
        }
        if (reboot_requested)
        {
            struct timespec pause = {1, 0};

            reboot_requested = 0;
            for (int i = 0; i < MAX_CLIENTS; i++)
            {
                if (clients[i].fd >= 0)
                {
                    drop(&clients[i]);
                }
            }
            nanosleep(&pause, NULL);
        }
        clock_gettime(CLOCK_MONOTONIC, &now);
        elapsed = (now.tv_sec - last.tv_sec) * 1000 +
                  (now.tv_nsec - last.tv_nsec) / 1000000;
        if (elapsed >= FIELD_MS)
        {
            last = now;
            for (int f = 0; f < speed; f++)
            {
                ctl_session_field(&session);
            }
        }
        ctl_hub_poll(&session.hub, op_now_ms(NULL));
        for (int i = 0; i < MAX_CLIENTS; i++)
        {
            if (clients[i].fd >= 0)
            {
                serve(&clients[i]);
            }
        }
    }
}

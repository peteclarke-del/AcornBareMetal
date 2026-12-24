/* Serves a synthetic machine over the control protocol on 127.0.0.1, for the
 * protocol tests: the same ctl_proto.c as the firmware, with its operations
 * filled from an acorn_machine. The ROM is a small loop that counts into &70.
 * Usage: ctl_host_server PORT ROOT [--electron] [--password PW]. ROOT is the
 * directory standing in for the card. The server runs until it is killed. */
#include "acorn_machine.h"
#include "ctl_bmp.h"
#include "ctl_proto.h"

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
static acorn_debug_t *debug;
static const char *root;
static const char *password;
static int is_electron;
static client_t clients[MAX_CLIENTS];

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

static void op_info(void *user, ctl_info_t *out)
{
    (void)user;
    out->machine = is_electron ? "electron" : "modelb";
    out->cpu = "6502";
    out->fw = "host";
    out->caps = "debug";
    out->paused = 0;
    out->fields = acorn_machine_field_count(machine);
}

static int op_regs(void *user, ctl_regs_t *out)
{
    acorn_debug_ctx_t r;

    (void)user;
    acorn_machine_regs(machine, &r);
    out->pc = r.pc;
    out->a = r.a;
    out->x = r.x;
    out->y = r.y;
    out->s = r.s;
    out->p = r.p;
    out->rom = r.rom_slot;
    out->cycles = acorn_machine_cycles(machine);
    return 0;
}

static int op_peek(void *user, acorn_space_t space, int bank, uint32_t addr,
                   uint8_t *out, size_t len)
{
    (void)user;
    if (acorn_machine_peek(machine, space, bank, addr, out, len) != 0)
    {
        return CTL_E_ADDR;
    }
    return 0;
}

static int op_poke(void *user, acorn_space_t space, int bank, uint32_t addr,
                   const uint8_t *in, size_t len)
{
    (void)user;
    if (acorn_machine_poke(machine, space, bank, addr, in, len) != 0)
    {
        return CTL_E_ADDR;
    }
    return 0;
}

static int op_key(void *user, const char *name, int down)
{
    (void)user;
    return acorn_machine_key_named(machine, name, down) == 0 ? 0 : CTL_E_ARG;
}

static int op_watch_set(void *user, uint16_t addr, uint16_t len, int rom)
{
    (void)user;
    return acorn_debug_watch_log(debug, addr, len, rom) > 0 ? 0 : CTL_E_ARG;
}

static int op_watched(void *user, ctl_watch_hit_t *out, uint32_t *total)
{
    acorn_watch_hit_t hits[CTL_WATCH_HITS];
    int n = acorn_debug_watch_recent(debug, hits, CTL_WATCH_HITS);

    (void)user;
    for (int i = 0; i < n; i++)
    {
        out[i].addr = hits[i].addr;
        out[i].pc = hits[i].pc;
        out[i].value = hits[i].value;
    }
    *total = debug->ring_count;
    return n;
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

static const ctl_ops_t ops = {op_info, op_regs,      op_peek,    op_poke,
                              op_key,  op_watch_set, op_watched, op_shot};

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

static void drop(client_t *c)
{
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
        out = ctl_proto_pending(&c->proto, &out_len);
        if (out_len == 0)
        {
            break;
        }
        if (send_all(c->fd, out, out_len) != 0)
        {
            drop(c);
            return;
        }
        ctl_proto_sent(&c->proto, out_len);
        if (c->pending_len == 0)
        {
            break;
        }
    }
    if (ctl_proto_done(&c->proto))
    {
        drop(c);
    }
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
        else if (strcmp(argv[i], "--password") == 0 && i + 1 < argc)
        {
            password = argv[++i];
        }
    }
    machine = acorn_machine_create(is_electron ? ACORN_ELECTRON : ACORN_BBC);
    debug = acorn_machine_debug_enable(machine);
    load_rom();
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
                    ctl_proto_init(&clients[i].proto, &ops, NULL,
                                   password != NULL,
                                   "00112233445566778899aabbccddeeff");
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
        clock_gettime(CLOCK_MONOTONIC, &now);
        elapsed = (now.tv_sec - last.tv_sec) * 1000 +
                  (now.tv_nsec - last.tv_nsec) / 1000000;
        if (elapsed >= FIELD_MS)
        {
            last = now;
            acorn_machine_run_field(machine);
        }
    }
}

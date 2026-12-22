#include "rfb_server.h"

#include "vnc_des.h"

#include <stdlib.h>
#include <string.h>

#define TILE 16
#define NAME_MAX_LEN 128
#define CUT_MAX 1024
#define ENC_RAW 0
#define ENC_HEXTILE 5

#define HEXTILE_RAW 0x01
#define HEXTILE_BG 0x02
#define HEXTILE_FG 0x04
#define HEXTILE_SUBRECTS 0x08
#define HEXTILE_COLOURED 0x10

enum phase {
    PH_VERSION, PH_SECTYPE, PH_AUTH, PH_INIT, PH_MSG, PH_SETPF, PH_SETENC,
    PH_ENCITEM, PH_KEY, PH_POINTER, PH_FBREQ, PH_CUTHDR, PH_CUTDATA
};

static const unsigned phase_need[] = {
    12, 1, 16, 1, 1, 19, 3, 4, 7, 5, 9, 7, 0
};

struct rfb_server {
    unsigned width, height, cols, rows;
    char name[NAME_MAX_LEN + 1];
    char password[RFB_PASSWORD_MAX + 1];
    rfb_key_fn key_fn;
    rfb_text_fn text_fn;
    void *context;

    uint8_t *out;
    size_t out_cap, out_len, out_pos;
    uint8_t *sent;
    uint8_t *force;

    enum phase phase;
    unsigned need, have;
    uint8_t buf[24];
    unsigned minor;
    uint8_t challenge[16];
    unsigned enc_left;
    uint32_t cut_remaining;
    size_t cut_have;
    char cut[CUT_MAX];
    int ready, closing;

    int hextile;
    unsigned bpp;
    int big_endian, true_colour;
    unsigned max[3], shift[3];
    int cmap_dirty;

    int have_pal;
    uint32_t sent_pal[RFB_PALETTE];
    int req_pending;
    unsigned req_x0, req_y0, req_x1, req_y1;

    uint32_t rng;
    rfb_random_fn random_fill;
    void *random_context;
};

static unsigned connections;

rfb_server_t *rfb_server_create(unsigned width, unsigned height,
                                const char *name)
{
    rfb_server_t *s;
    size_t tiles, i;

    if (width == 0 || height == 0 || width > 8192 || height > 8192) {
        return NULL;
    }
    s = calloc(1, sizeof *s);
    if (!s) {
        return NULL;
    }
    s->width = width;
    s->height = height;
    s->cols = (width + TILE - 1) / TILE;
    s->rows = (height + TILE - 1) / TILE;
    tiles = (size_t)s->cols * s->rows;
    s->out_cap = 2048 + (size_t)width * height * 4 + tiles * 13;
    s->out = malloc(s->out_cap);
    s->sent = malloc((size_t)width * height);
    s->force = malloc(tiles);
    if (!s->out || !s->sent || !s->force) {
        rfb_server_destroy(s);
        return NULL;
    }
    for (i = 0; name && name[i] && i < NAME_MAX_LEN; i++) {
        s->name[i] = name[i];
    }
    s->name[i] = '\0';
    return s;
}

void rfb_server_destroy(rfb_server_t *s)
{
    if (!s) {
        return;
    }
    free(s->out);
    free(s->sent);
    free(s->force);
    free(s);
}

void rfb_server_set_password(rfb_server_t *s, const char *password)
{
    size_t i;

    memset(s->password, 0, sizeof s->password);
    for (i = 0; password && password[i] && i < RFB_PASSWORD_MAX; i++) {
        s->password[i] = password[i];
    }
}

void rfb_server_set_handlers(rfb_server_t *s, rfb_key_fn key,
                             rfb_text_fn text, void *context)
{
    s->key_fn = key;
    s->text_fn = text;
    s->context = context;
}

/* Output */

static void put(rfb_server_t *s, const void *data, size_t n)
{
    if (n > s->out_cap - s->out_len) {
        s->closing = 1;
        return;
    }
    memcpy(s->out + s->out_len, data, n);
    s->out_len += n;
}

static void put8(rfb_server_t *s, unsigned v)
{
    uint8_t b = (uint8_t)v;

    put(s, &b, 1);
}

static void put16(rfb_server_t *s, unsigned v)
{
    uint8_t b[2] = { (uint8_t)(v >> 8), (uint8_t)v };

    put(s, b, 2);
}

static void put32(rfb_server_t *s, uint32_t v)
{
    uint8_t b[4] = { (uint8_t)(v >> 24), (uint8_t)(v >> 16),
                     (uint8_t)(v >> 8), (uint8_t)v };

    put(s, b, 4);
}

static void put_string(rfb_server_t *s, const char *text)
{
    size_t n = strlen(text);

    put32(s, (uint32_t)n);
    put(s, text, n);
}

/* Connection state */

static void reset_format(rfb_server_t *s)
{
    s->bpp = 32;
    s->big_endian = 0;
    s->true_colour = 1;
    s->max[0] = s->max[1] = s->max[2] = 255;
    s->shift[0] = 16;
    s->shift[1] = 8;
    s->shift[2] = 0;
    s->cmap_dirty = 0;
}

static void set_phase(rfb_server_t *s, enum phase p)
{
    s->phase = p;
    s->need = phase_need[p];
    s->have = 0;
}

static void force_all(rfb_server_t *s)
{
    memset(s->force, 1, (size_t)s->cols * s->rows);
}

void rfb_server_connect(rfb_server_t *s)
{
    uint32_t seed;

    seed = (uint32_t)(uintptr_t)s * 2654435761u + ++connections * 40503u +
           0x9e3779b9u;
    s->out_len = s->out_pos = 0;
    s->ready = s->closing = 0;
    s->hextile = 0;
    s->enc_left = 0;
    s->cut_remaining = 0;
    s->req_pending = 0;
    s->have_pal = 0;
    s->rng = seed ? seed : 1;
    reset_format(s);
    force_all(s);
    set_phase(s, PH_VERSION);
    put(s, "RFB 003.008\n", 12);
}

static uint32_t next_random(rfb_server_t *s)
{
    uint32_t x = s->rng;

    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    s->rng = x;
    return x;
}

/* Handshake */

static void send_server_init(rfb_server_t *s)
{
    put16(s, s->width);
    put16(s, s->height);
    put8(s, 32);
    put8(s, 24);
    put8(s, 0);
    put8(s, 1);
    put16(s, 255);
    put16(s, 255);
    put16(s, 255);
    put8(s, 16);
    put8(s, 8);
    put8(s, 0);
    put8(s, 0);
    put8(s, 0);
    put8(s, 0);
    put_string(s, s->name);
}

void rfb_server_set_random(rfb_server_t *s, rfb_random_fn fill,
                           void *context)
{
    s->random_fill = fill;
    s->random_context = context;
}

static void send_challenge(rfb_server_t *s)
{
    unsigned i;

    if (s->random_fill != NULL) {
        s->random_fill(s->random_context, s->challenge, 16);
    } else {
        for (i = 0; i < 16; i++) {
            s->challenge[i] = (uint8_t)(next_random(s) >> 11);
        }
    }
    put(s, s->challenge, 16);
}

static int has_password(const rfb_server_t *s)
{
    return s->password[0] != '\0';
}

static int digit3(const uint8_t *p)
{
    if (p[0] < '0' || p[0] > '9' || p[1] < '0' || p[1] > '9' ||
        p[2] < '0' || p[2] > '9') {
        return -1;
    }
    return (p[0] - '0') * 100 + (p[1] - '0') * 10 + (p[2] - '0');
}

static int on_version(rfb_server_t *s)
{
    int major, minor;

    if (memcmp(s->buf, "RFB ", 4) != 0 || s->buf[7] != '.' ||
        s->buf[11] != '\n') {
        return -1;
    }
    major = digit3(s->buf + 4);
    minor = digit3(s->buf + 8);
    if (major != 3 || minor < 0) {
        return -1;
    }
    s->minor = minor >= 8 ? 8 : minor == 7 ? 7 : 3;
    if (s->minor == 3) {
        put32(s, has_password(s) ? 2 : 1);
        if (has_password(s)) {
            send_challenge(s);
            set_phase(s, PH_AUTH);
        } else {
            set_phase(s, PH_INIT);
        }
        return 0;
    }
    put8(s, 1);
    put8(s, has_password(s) ? 2 : 1);
    set_phase(s, PH_SECTYPE);
    return 0;
}

static int on_sectype(rfb_server_t *s)
{
    unsigned want = has_password(s) ? 2 : 1;

    if (s->buf[0] != want) {
        return -1;
    }
    if (want == 2) {
        send_challenge(s);
        set_phase(s, PH_AUTH);
        return 0;
    }
    if (s->minor == 8) {
        put32(s, 0);
    }
    set_phase(s, PH_INIT);
    return 0;
}

static int on_auth(rfb_server_t *s)
{
    uint8_t expect[16];
    unsigned diff = 0, i;

    vnc_auth_response(s->password, s->challenge, expect);
    for (i = 0; i < 16; i++) {
        diff |= (unsigned)(expect[i] ^ s->buf[i]);
    }
    if (diff == 0) {
        put32(s, 0);
        set_phase(s, PH_INIT);
        return 0;
    }
    put32(s, 1);
    if (s->minor == 8) {
        put_string(s, "Authentication failed");
    }
    return -1;
}

/* Client messages */

static unsigned get16(const uint8_t *p)
{
    return ((unsigned)p[0] << 8) | p[1];
}

static uint32_t get32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

static int on_set_pixel_format(rfb_server_t *s)
{
    const uint8_t *p = s->buf + 3;
    unsigned bpp = p[0], i;

    if (bpp != 8 && bpp != 16 && bpp != 32) {
        return -1;
    }
    if (p[3]) {
        unsigned max[3] = { get16(p + 4), get16(p + 6), get16(p + 8) };

        for (i = 0; i < 3; i++) {
            if (max[i] == 0 || p[10 + i] > 31) {
                return -1;
            }
            s->max[i] = max[i];
            s->shift[i] = p[10 + i];
        }
        s->true_colour = 1;
    } else {
        s->true_colour = 0;
        s->cmap_dirty = 1;
    }
    s->bpp = bpp;
    s->big_endian = p[2] != 0;
    force_all(s);
    return 0;
}

static int on_encoding(rfb_server_t *s)
{
    if (get32(s->buf) == ENC_HEXTILE) {
        s->hextile = 1;
    }
    return 0;
}

static void on_request(rfb_server_t *s)
{
    const uint8_t *p = s->buf;
    unsigned x = get16(p + 1), y = get16(p + 3);
    unsigned w = get16(p + 5), h = get16(p + 7);
    unsigned x1, y1, tx, ty;

    if (x > s->width) {
        x = s->width;
    }
    if (y > s->height) {
        y = s->height;
    }
    x1 = w > s->width - x ? s->width : x + w;
    y1 = h > s->height - y ? s->height : y + h;
    if (!s->req_pending) {
        s->req_x0 = x;
        s->req_y0 = y;
        s->req_x1 = x1;
        s->req_y1 = y1;
    } else {
        if (x < s->req_x0) {
            s->req_x0 = x;
        }
        if (y < s->req_y0) {
            s->req_y0 = y;
        }
        if (x1 > s->req_x1) {
            s->req_x1 = x1;
        }
        if (y1 > s->req_y1) {
            s->req_y1 = y1;
        }
    }
    s->req_pending = 1;
    if (p[0] == 0 && x1 > x && y1 > y) {
        for (ty = y / TILE; ty <= (y1 - 1) / TILE; ty++) {
            for (tx = x / TILE; tx <= (x1 - 1) / TILE; tx++) {
                s->force[(size_t)ty * s->cols + tx] = 1;
            }
        }
    }
}

static int dispatch(rfb_server_t *s)
{
    switch (s->phase) {
    case PH_VERSION:
        return on_version(s);
    case PH_SECTYPE:
        return on_sectype(s);
    case PH_AUTH:
        return on_auth(s);
    case PH_INIT:
        send_server_init(s);
        s->ready = 1;
        set_phase(s, PH_MSG);
        return 0;
    case PH_MSG:
        switch (s->buf[0]) {
        case 0:
            set_phase(s, PH_SETPF);
            return 0;
        case 2:
            s->hextile = 0;
            set_phase(s, PH_SETENC);
            return 0;
        case 3:
            set_phase(s, PH_FBREQ);
            return 0;
        case 4:
            set_phase(s, PH_KEY);
            return 0;
        case 5:
            set_phase(s, PH_POINTER);
            return 0;
        case 6:
            set_phase(s, PH_CUTHDR);
            return 0;
        default:
            return -1;
        }
    case PH_SETPF:
        if (on_set_pixel_format(s) < 0) {
            return -1;
        }
        set_phase(s, PH_MSG);
        return 0;
    case PH_SETENC:
        s->enc_left = get16(s->buf + 1);
        set_phase(s, s->enc_left ? PH_ENCITEM : PH_MSG);
        return 0;
    case PH_ENCITEM:
        on_encoding(s);
        s->enc_left--;
        set_phase(s, s->enc_left ? PH_ENCITEM : PH_MSG);
        return 0;
    case PH_KEY:
        if (s->key_fn) {
            s->key_fn(s->context, get32(s->buf + 3), s->buf[0] != 0);
        }
        set_phase(s, PH_MSG);
        return 0;
    case PH_POINTER:
        set_phase(s, PH_MSG);
        return 0;
    case PH_FBREQ:
        on_request(s);
        set_phase(s, PH_MSG);
        return 0;
    case PH_CUTHDR:
        s->cut_remaining = get32(s->buf + 3);
        s->cut_have = 0;
        if (s->cut_remaining == 0) {
            if (s->text_fn) {
                s->text_fn(s->context, s->cut, 0);
            }
            set_phase(s, PH_MSG);
        } else {
            s->phase = PH_CUTDATA;
        }
        return 0;
    case PH_CUTDATA:
        break;
    }
    return -1;
}

int rfb_server_receive(rfb_server_t *s, const uint8_t *data, size_t len)
{
    if (s->closing) {
        return -1;
    }
    while (len > 0) {
        size_t n;

        if (s->phase == PH_CUTDATA) {
            n = len < s->cut_remaining ? len : s->cut_remaining;
            if (s->cut_have < CUT_MAX) {
                size_t room = CUT_MAX - s->cut_have;
                size_t keep = n < room ? n : room;

                memcpy(s->cut + s->cut_have, data, keep);
                s->cut_have += keep;
            }
            s->cut_remaining -= (uint32_t)n;
            data += n;
            len -= n;
            if (s->cut_remaining == 0) {
                if (s->text_fn) {
                    s->text_fn(s->context, s->cut, s->cut_have);
                }
                set_phase(s, PH_MSG);
            }
            continue;
        }
        n = s->need - s->have;
        if (n > len) {
            n = len;
        }
        memcpy(s->buf + s->have, data, n);
        s->have += (unsigned)n;
        data += n;
        len -= n;
        if (s->have == s->need) {
            s->have = 0;
            if (dispatch(s) < 0 || s->closing) {
                s->closing = 1;
                return -1;
            }
        }
    }
    return 0;
}

int rfb_server_update(rfb_server_t *s, const uint8_t *canvas,
                      const uint32_t palette[RFB_PALETTE])
{
    (void)s;
    (void)canvas;
    (void)palette;
    return 0;
}

size_t rfb_server_pending(const rfb_server_t *s, const uint8_t **data)
{
    *data = s->out + s->out_pos;
    return s->out_len - s->out_pos;
}

void rfb_server_sent(rfb_server_t *s, size_t len)
{
    s->out_pos += len;
    if (s->out_pos >= s->out_len) {
        s->out_pos = s->out_len = 0;
    }
}

int rfb_server_ready(const rfb_server_t *s)
{
    return s->ready;
}

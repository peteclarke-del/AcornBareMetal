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
    unsigned auth_failures; /* since the client connected */
    rfb_key_fn key_fn;
    rfb_text_fn text_fn;
    rfb_pointer_fn pointer_fn;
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

void rfb_server_set_pointer(rfb_server_t *s, rfb_pointer_fn pointer)
{
    s->pointer_fn = pointer;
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

static void put_pixel(rfb_server_t *s, uint32_t v)
{
    unsigned n = s->bpp / 8, i;
    uint8_t b[4];

    for (i = 0; i < n; i++) {
        unsigned at = s->big_endian ? n - 1 - i : i;

        b[at] = (uint8_t)(v >> (8 * i));
    }
    put(s, b, n);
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
    s->auth_failures = 0;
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
    s->auth_failures++;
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
        if (s->pointer_fn) {
            s->pointer_fn(s->context, s->buf[0], get16(s->buf + 1),
                          get16(s->buf + 3));
        }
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

/* Updates */

static uint32_t pixel_value(const rfb_server_t *s, unsigned index,
                            uint32_t colour)
{
    unsigned c[3], i;
    uint32_t v = 0;

    if (!s->true_colour) {
        return index;
    }
    c[0] = (colour >> 16) & 255;
    c[1] = (colour >> 8) & 255;
    c[2] = colour & 255;
    for (i = 0; i < 3; i++) {
        v |= (uint32_t)((c[i] * s->max[i] + 127) / 255) << s->shift[i];
    }
    return v;
}

typedef struct {
    uint32_t value[RFB_PALETTE];
    int bg_valid, fg_valid;
    unsigned bg, fg;
} hextile_state_t;

static void encode_tile(rfb_server_t *s, const uint8_t *canvas, unsigned x0,
                        unsigned y0, unsigned tw, unsigned th,
                        hextile_state_t *hs)
{
    uint8_t t[TILE * TILE], covered[TILE * TILE];
    uint8_t sx[TILE * TILE], sy[TILE * TILE], sw[TILE * TILE],
            sh[TILE * TILE], sc[TILE * TILE];
    unsigned count[RFB_PALETTE] = { 0 };
    unsigned bpp = s->bpp / 8, x, y, i, bg = 0, nsub = 0, ncol = 0, fg = 0;
    size_t raw_size, size_fg, size_col, solid_size;
    int bg_spec, fg_spec;

    for (y = 0; y < th; y++) {
        for (x = 0; x < tw; x++) {
            uint8_t v = canvas[(size_t)(y0 + y) * s->width + x0 + x] &
                        (RFB_PALETTE - 1);

            t[y * tw + x] = v;
            count[v]++;
        }
    }
    for (i = 1; i < RFB_PALETTE; i++) {
        if (count[i] > count[bg]) {
            bg = i;
        }
    }
    memset(covered, 0, (size_t)tw * th);
    for (y = 0; y < th; y++) {
        for (x = 0; x < tw; x++) {
            unsigned c = t[y * tw + x], w = 1, h = 1, yy, xx;

            if (c == bg || covered[y * tw + x]) {
                continue;
            }
            while (x + w < tw && t[y * tw + x + w] == c &&
                   !covered[y * tw + x + w]) {
                w++;
            }
            for (;;) {
                int ok;

                if (y + h >= th) {
                    break;
                }
                ok = 1;
                for (xx = 0; xx < w; xx++) {
                    if (t[(y + h) * tw + x + xx] != c ||
                        covered[(y + h) * tw + x + xx]) {
                        ok = 0;
                        break;
                    }
                }
                if (!ok) {
                    break;
                }
                h++;
            }
            for (yy = 0; yy < h; yy++) {
                memset(&covered[(y + yy) * tw + x], 1, w);
            }
            sx[nsub] = (uint8_t)x;
            sy[nsub] = (uint8_t)y;
            sw[nsub] = (uint8_t)w;
            sh[nsub] = (uint8_t)h;
            sc[nsub] = (uint8_t)c;
            nsub++;
        }
    }
    for (i = 0; i < RFB_PALETTE; i++) {
        if (i != bg && count[i]) {
            ncol++;
            fg = i;
        }
    }

    bg_spec = !(hs->bg_valid && hs->bg == bg);
    fg_spec = !(hs->fg_valid && hs->fg == fg);
    raw_size = 1 + (size_t)tw * th * bpp;
    solid_size = 1 + (bg_spec ? bpp : 0);
    size_fg = solid_size + (fg_spec ? bpp : 0) + 1 + 2 * (size_t)nsub;
    size_col = solid_size + 1 + (size_t)nsub * (bpp + 2);

    if (nsub == 0) {
        put8(s, bg_spec ? HEXTILE_BG : 0);
        if (bg_spec) {
            put_pixel(s, hs->value[bg]);
        }
    } else if (ncol == 1 && size_fg <= size_col && size_fg < raw_size) {
        put8(s, HEXTILE_SUBRECTS | (bg_spec ? HEXTILE_BG : 0) |
                    (fg_spec ? HEXTILE_FG : 0));
        if (bg_spec) {
            put_pixel(s, hs->value[bg]);
        }
        if (fg_spec) {
            put_pixel(s, hs->value[fg]);
        }
        put8(s, nsub);
        for (i = 0; i < nsub; i++) {
            put8(s, (sx[i] << 4) | sy[i]);
            put8(s, (unsigned)(((sw[i] - 1) << 4) | (sh[i] - 1)));
        }
        hs->fg = fg;
        hs->fg_valid = 1;
    } else if (size_col < raw_size) {
        put8(s, HEXTILE_SUBRECTS | HEXTILE_COLOURED |
                    (bg_spec ? HEXTILE_BG : 0));
        if (bg_spec) {
            put_pixel(s, hs->value[bg]);
        }
        put8(s, nsub);
        for (i = 0; i < nsub; i++) {
            put_pixel(s, hs->value[sc[i]]);
            put8(s, (sx[i] << 4) | sy[i]);
            put8(s, (unsigned)(((sw[i] - 1) << 4) | (sh[i] - 1)));
        }
        hs->fg_valid = 0;
    } else {
        put8(s, HEXTILE_RAW);
        for (i = 0; i < tw * th; i++) {
            put_pixel(s, hs->value[t[i]]);
        }
        hs->bg_valid = hs->fg_valid = 0;
        return;
    }
    hs->bg = bg;
    hs->bg_valid = 1;
}

static void encode_run(rfb_server_t *s, const uint8_t *canvas,
                       const hextile_state_t *palette_values, unsigned ty,
                       unsigned tx0, unsigned tx1)
{
    unsigned x0 = tx0 * TILE, y0 = ty * TILE;
    unsigned x1 = tx1 * TILE;
    unsigned th = s->height - y0 < TILE ? s->height - y0 : TILE;
    unsigned tx, x, y;

    if (x1 > s->width) {
        x1 = s->width;
    }
    put16(s, x0);
    put16(s, y0);
    put16(s, x1 - x0);
    put16(s, th);
    put32(s, s->hextile ? ENC_HEXTILE : ENC_RAW);
    if (s->hextile) {
        hextile_state_t hs = *palette_values;

        for (tx = tx0; tx < tx1; tx++) {
            unsigned tw = s->width - tx * TILE < TILE ?
                          s->width - tx * TILE : TILE;

            encode_tile(s, canvas, tx * TILE, y0, tw, th, &hs);
        }
    } else {
        for (y = 0; y < th; y++) {
            for (x = x0; x < x1; x++) {
                put_pixel(s, palette_values->value[
                    canvas[(size_t)(y0 + y) * s->width + x] &
                    (RFB_PALETTE - 1)]);
            }
        }
    }
}

static int tile_changed(const rfb_server_t *s, const uint8_t *canvas,
                        unsigned tx, unsigned ty)
{
    unsigned x0 = tx * TILE, y0 = ty * TILE, y;
    unsigned tw = s->width - x0 < TILE ? s->width - x0 : TILE;
    unsigned th = s->height - y0 < TILE ? s->height - y0 : TILE;

    if (s->force[(size_t)ty * s->cols + tx]) {
        return 1;
    }
    for (y = 0; y < th; y++) {
        size_t at = (size_t)(y0 + y) * s->width + x0;

        if (memcmp(canvas + at, s->sent + at, tw) != 0) {
            return 1;
        }
    }
    return 0;
}

static void commit_tile(rfb_server_t *s, const uint8_t *canvas, unsigned tx,
                        unsigned ty)
{
    unsigned x0 = tx * TILE, y0 = ty * TILE, y;
    unsigned tw = s->width - x0 < TILE ? s->width - x0 : TILE;
    unsigned th = s->height - y0 < TILE ? s->height - y0 : TILE;

    for (y = 0; y < th; y++) {
        size_t at = (size_t)(y0 + y) * s->width + x0;

        memcpy(s->sent + at, canvas + at, tw);
    }
    s->force[(size_t)ty * s->cols + tx] = 0;
}

int rfb_server_update(rfb_server_t *s, const uint8_t *canvas,
                      const uint32_t palette[RFB_PALETTE])
{
    hextile_state_t hs;
    size_t start, count_at;
    unsigned tx0, tx1, ty0, ty1, tx, ty, rects = 0, i;
    int pal_changed, send_map;

    if (!s->ready || s->closing || !s->req_pending ||
        s->out_len != s->out_pos) {
        return 0;
    }
    if (s->req_x1 <= s->req_x0 || s->req_y1 <= s->req_y0) {
        s->req_pending = 0;
        return 0;
    }
    pal_changed = !s->have_pal ||
                  memcmp(s->sent_pal, palette, sizeof s->sent_pal) != 0;
    if (pal_changed) {
        force_all(s);
    }
    send_map = !s->true_colour && (pal_changed || s->cmap_dirty);
    for (i = 0; i < RFB_PALETTE; i++) {
        hs.value[i] = pixel_value(s, i, palette[i]);
    }
    hs.bg_valid = hs.fg_valid = 0;
    hs.bg = hs.fg = 0;

    s->out_len = s->out_pos = 0;
    start = 0;
    if (send_map) {
        put8(s, 1);
        put8(s, 0);
        put16(s, 0);
        put16(s, RFB_PALETTE);
        for (i = 0; i < RFB_PALETTE; i++) {
            put16(s, ((palette[i] >> 16) & 255) * 257);
            put16(s, ((palette[i] >> 8) & 255) * 257);
            put16(s, (palette[i] & 255) * 257);
        }
    }
    put8(s, 0);
    put8(s, 0);
    count_at = s->out_len;
    put16(s, 0);

    tx0 = s->req_x0 / TILE;
    tx1 = (s->req_x1 - 1) / TILE;
    ty0 = s->req_y0 / TILE;
    ty1 = (s->req_y1 - 1) / TILE;
    for (ty = ty0; ty <= ty1; ty++) {
        tx = tx0;
        while (tx <= tx1) {
            unsigned run;

            if (!tile_changed(s, canvas, tx, ty)) {
                tx++;
                continue;
            }
            run = tx;
            while (run <= tx1 && tile_changed(s, canvas, run, ty)) {
                run++;
            }
            encode_run(s, canvas, &hs, ty, tx, run);
            for (i = tx; i < run; i++) {
                commit_tile(s, canvas, i, ty);
            }
            rects++;
            tx = run;
        }
    }
    if (rects == 0 || s->closing) {
        s->out_len = s->out_pos = start;
        return 0;
    }
    s->out[count_at] = (uint8_t)(rects >> 8);
    s->out[count_at + 1] = (uint8_t)rects;
    memcpy(s->sent_pal, palette, sizeof s->sent_pal);
    s->have_pal = 1;
    if (send_map) {
        s->cmap_dirty = 0;
    }
    s->req_pending = 0;
    return 1;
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

int rfb_server_authenticated(const rfb_server_t *s)
{
    return s->phase >= PH_INIT;
}

unsigned rfb_server_auth_failures(const rfb_server_t *s)
{
    return s->auth_failures;
}

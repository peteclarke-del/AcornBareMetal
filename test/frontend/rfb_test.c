/* Unit tests for the RFB server. */
#include "rfb_server.h"
#include "vnc_des.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

#define W 50
#define H 37

static uint32_t rng_state = 12345;

static uint32_t rnd(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 17;
    rng_state ^= rng_state << 5;
    return rng_state;
}

static uint32_t palette[RFB_PALETTE];
static uint8_t canvas[W * H];

static void init_palette(void)
{
    unsigned i;

    for (i = 0; i < RFB_PALETTE; i++) {
        palette[i] = ((i * 17u) << 16) | ((255u - i * 23u) << 8) |
                     (i * 11u + 40u);
    }
}

/* Test connection: the server, the bytes it has sent, and callbacks seen. */

typedef struct {
    rfb_server_t *server;
    uint8_t out[1 << 20];
    size_t out_len;
    uint32_t keys[64];
    int key_down[64];
    int nkeys;
    char text[2048];
    size_t text_len;
    int ntext;
    int npointer;
    unsigned pbuttons, px, py;
} conn_t;

static conn_t sess;

static void on_key(void *context, uint32_t keysym, int down)
{
    conn_t *s = context;

    if (s->nkeys < 64) {
        s->keys[s->nkeys] = keysym;
        s->key_down[s->nkeys] = down;
    }
    s->nkeys++;
}

static void on_pointer(void *context, unsigned buttons, unsigned x,
                       unsigned y)
{
    conn_t *s = context;

    s->npointer++;
    s->pbuttons = buttons;
    s->px = x;
    s->py = y;
}

static void on_text(void *context, const char *text, size_t len)
{
    conn_t *s = context;

    memcpy(s->text, text, len);
    s->text_len = len;
    s->ntext++;
}

static void conn_open(const char *password)
{
    memset(&sess.keys, 0, sizeof sess.keys);
    sess.nkeys = sess.ntext = sess.npointer = 0;
    sess.text_len = 0;
    sess.out_len = 0;
    sess.server = rfb_server_create(W, H, "test");
    rfb_server_set_password(sess.server, password);
    rfb_server_set_handlers(sess.server, on_key, on_text, &sess);
    rfb_server_set_pointer(sess.server, on_pointer);
    rfb_server_connect(sess.server);
}

static void conn_close(void)
{
    rfb_server_destroy(sess.server);
}

/* Moves everything the server has queued into sess.out. */
static void drain(void)
{
    const uint8_t *data;
    size_t n;

    while ((n = rfb_server_pending(sess.server, &data)) > 0) {
        memcpy(sess.out + sess.out_len, data, n);
        sess.out_len += n;
        rfb_server_sent(sess.server, n);
    }
}

static int feed(const uint8_t *data, size_t len)
{
    return rfb_server_receive(sess.server, data, len);
}

static int feed_slowly(const uint8_t *data, size_t len)
{
    size_t i;
    int r = 0;

    for (i = 0; i < len && r == 0; i++) {
        r = rfb_server_receive(sess.server, data + i, 1);
    }
    return r;
}

static void put32be(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

static uint32_t get32be(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) |
           ((uint32_t)p[2] << 8) | p[3];
}

static unsigned get16be(const uint8_t *p)
{
    return ((unsigned)p[0] << 8) | p[1];
}

/* Handshake */

static int handshake(unsigned minor, const char *password, int slow,
                     const char *client_password)
{
    char version[13];
    uint8_t type, response[16];
    int (*send)(const uint8_t *, size_t) = slow ? feed_slowly : feed;
    size_t at;

    conn_open(password);
    drain();
    CHECK(sess.out_len == 12 && memcmp(sess.out, "RFB 003.008\n", 12) == 0);
    sprintf(version, "RFB 003.%03u\n", minor);
    CHECK(send((const uint8_t *)version, 12) == 0);
    sess.out_len = 0;
    drain();
    if (minor == 3) {
        CHECK(sess.out_len >= 4);
        type = (uint8_t)get32be(sess.out);
        at = 4;
    } else {
        CHECK(sess.out_len == 2 && sess.out[0] == 1);
        type = sess.out[1];
        CHECK(send(&type, 1) == 0);
        sess.out_len = 0;
        drain();
        at = 0;
    }
    CHECK(type == (password && *password ? 2 : 1));
    if (type == 2) {
        CHECK(sess.out_len == at + 16);
        vnc_auth_response(client_password, sess.out + at, response);
        sess.out_len = 0;
        if (send(response, 16) < 0) {
            drain();
            return -1;
        }
        drain();
        CHECK(sess.out_len == 4 && get32be(sess.out) == 0);
        CHECK(rfb_server_authenticated(sess.server));
    } else if (minor == 8) {
        CHECK(sess.out_len == 4 && get32be(sess.out) == 0);
    } else {
        CHECK(sess.out_len == (minor == 3 ? 4u : 0u));
    }
    {
        uint8_t shared = 1;

        sess.out_len = 0;
        CHECK(send(&shared, 1) == 0);
        drain();
    }
    CHECK(rfb_server_ready(sess.server));
    CHECK(sess.out_len > 24);
    CHECK(get16be(sess.out) == W && get16be(sess.out + 2) == H);
    CHECK(sess.out[4] == 32 && sess.out[5] == 24 && sess.out[6] == 0 &&
          sess.out[7] == 1);
    CHECK(get16be(sess.out + 8) == 255 && sess.out[14] == 16 &&
          sess.out[15] == 8 && sess.out[16] == 0);
    CHECK(get32be(sess.out + 20) == 4 &&
          memcmp(sess.out + 24, "test", 4) == 0);
    CHECK(sess.out_len == 28);
    return 0;
}

static void fill_random(void *context, uint8_t *out, size_t len)
{
    unsigned *calls = context;
    size_t i;

    for (i = 0; i < len; i++) {
        out[i] = (uint8_t)(0xA0u + i + *calls);
    }
    (*calls)++;
}

/* A supplied random source gives each connection's challenge. */
static void test_random_challenge(void)
{
    static const char version[] = "RFB 003.008\n";
    unsigned calls = 0;
    uint8_t type = 2;

    for (int round = 0; round < 2; round++) {
        conn_open("secret");
        rfb_server_set_random(sess.server, fill_random, &calls);
        rfb_server_connect(sess.server);
        drain();
        CHECK(feed((const uint8_t *)version, 12) == 0);
        drain();
        sess.out_len = 0;
        CHECK(feed(&type, 1) == 0);
        drain();
        CHECK(sess.out_len == 16);
        CHECK(sess.out[0] == (uint8_t)(0xA0u + round) &&
              sess.out[15] == (uint8_t)(0xAFu + round));
        conn_close();
    }
    CHECK(calls == 2);
}

static void test_handshakes(void)
{
    unsigned minors[3] = { 3, 7, 8 }, i, slow;

    for (i = 0; i < 3; i++) {
        for (slow = 0; slow < 2; slow++) {
            CHECK(handshake(minors[i], NULL, (int)slow, "") == 0);
            conn_close();
            CHECK(handshake(minors[i], "", (int)slow, "") == 0);
            conn_close();
            CHECK(handshake(minors[i], "secret", (int)slow, "secret") == 0);
            conn_close();
            CHECK(handshake(minors[i], "longpassword", (int)slow,
                            "longpass") == 0);
            conn_close();
        }
    }
}

static void test_wrong_password(void)
{
    unsigned minors[3] = { 3, 7, 8 }, i;

    for (i = 0; i < 3; i++) {
        uint8_t type = 2;
        char version[13];

        conn_open("secret");
        drain();
        sprintf(version, "RFB 003.%03u\n", minors[i]);
        feed((const uint8_t *)version, 12);
        if (minors[i] != 3) {
            feed(&type, 1);
        }
        sess.out_len = 0;
        {
            uint8_t bad[16] = { 0 };

            drain();
            CHECK(!rfb_server_authenticated(sess.server));
            CHECK(rfb_server_auth_failures(sess.server) == 0);
            CHECK(feed(bad, 16) == -1);
            CHECK(!rfb_server_authenticated(sess.server));
            CHECK(rfb_server_auth_failures(sess.server) == 1);
        }
        sess.out_len = 0;
        drain();
        CHECK(get32be(sess.out) == 1);
        if (minors[i] == 8) {
            CHECK(sess.out_len > 8 &&
                  get32be(sess.out + 4) == sess.out_len - 8);
        } else {
            CHECK(sess.out_len == 4);
        }
        CHECK(!rfb_server_ready(sess.server));
        CHECK(feed(&type, 1) == -1);
        conn_close();
    }
}

static void test_bad_version_and_type(void)
{
    uint8_t msg = 9;

    conn_open(NULL);
    CHECK(feed((const uint8_t *)"HTTP/1.1 200\n", 12) == -1);
    conn_close();

    conn_open(NULL);
    CHECK(feed((const uint8_t *)"RFB 004.000\n", 12) == -1);
    conn_close();

    CHECK(handshake(8, NULL, 0, "") == 0);
    CHECK(feed(&msg, 1) == -1);
    conn_close();
}

/* Client message builders */

typedef struct {
    unsigned bpp, big_endian, true_colour;
    unsigned max[3], shift[3];
} pixfmt_t;

static const pixfmt_t fmt_rgb32 = { 32, 0, 1, { 255, 255, 255 }, { 16, 8, 0 } };

static void send_pixel_format(const pixfmt_t *f)
{
    uint8_t m[20] = { 0 };

    m[4] = (uint8_t)f->bpp;
    m[5] = (uint8_t)(f->bpp == 32 ? 24 : f->bpp);
    m[6] = (uint8_t)f->big_endian;
    m[7] = (uint8_t)f->true_colour;
    m[8] = (uint8_t)(f->max[0] >> 8);
    m[9] = (uint8_t)f->max[0];
    m[10] = (uint8_t)(f->max[1] >> 8);
    m[11] = (uint8_t)f->max[1];
    m[12] = (uint8_t)(f->max[2] >> 8);
    m[13] = (uint8_t)f->max[2];
    m[14] = (uint8_t)f->shift[0];
    m[15] = (uint8_t)f->shift[1];
    m[16] = (uint8_t)f->shift[2];
    CHECK(feed(m, 20) == 0);
}

static void send_encodings(const int32_t *list, unsigned n)
{
    uint8_t m[4 + 4 * 16] = { 2, 0, 0, (uint8_t)n };
    unsigned i;

    for (i = 0; i < n; i++) {
        put32be(m + 4 + 4 * i, (uint32_t)list[i]);
    }
    CHECK(feed(m, 4 + 4 * n) == 0);
}

static void send_request(int incremental, unsigned x, unsigned y, unsigned w,
                         unsigned h)
{
    uint8_t m[10] = { 3, (uint8_t)incremental, (uint8_t)(x >> 8), (uint8_t)x,
                      (uint8_t)(y >> 8), (uint8_t)y, (uint8_t)(w >> 8),
                      (uint8_t)w, (uint8_t)(h >> 8), (uint8_t)h };

    CHECK(feed(m, 10) == 0);
}

static void send_key(uint32_t keysym, int down)
{
    uint8_t m[8] = { 4, (uint8_t)down, 0, 0 };

    put32be(m + 4, keysym);
    CHECK(feed(m, 8) == 0);
}

/* Update decoder */

typedef struct {
    unsigned rects;
    unsigned rx[2048], ry[2048], rw[2048], rh[2048];
    unsigned maps;
    uint32_t map[RFB_PALETTE][3];
    int hextile_rects, raw_rects;
} decoded_t;

typedef struct {
    const uint8_t *p;
    size_t left;
    int bad;
} cursor_t;

static const uint8_t *take(cursor_t *c, size_t n)
{
    const uint8_t *r = c->p;

    if (n > c->left) {
        c->bad = 1;
        return NULL;
    }
    c->p += n;
    c->left -= n;
    return r;
}

static uint32_t read_pixel(cursor_t *c, const pixfmt_t *f)
{
    unsigned n = f->bpp / 8, i;
    const uint8_t *b = take(c, n);
    uint32_t v = 0;

    if (!b) {
        return 0;
    }
    for (i = 0; i < n; i++) {
        v |= (uint32_t)b[f->big_endian ? n - 1 - i : i] << (8 * i);
    }
    return v;
}

static void fill_rect(uint32_t *fb, unsigned x, unsigned y, unsigned w,
                      unsigned h, uint32_t v)
{
    unsigned i, j;

    for (j = 0; j < h; j++) {
        for (i = 0; i < w; i++) {
            fb[(y + j) * W + x + i] = v;
        }
    }
}

static void decode_hextile(cursor_t *c, const pixfmt_t *f, uint32_t *fb,
                           unsigned rx, unsigned ry, unsigned rw, unsigned rh)
{
    uint32_t bg = 0, fg = 0;
    unsigned ty, tx;

    for (ty = ry; ty < ry + rh && !c->bad; ty += 16) {
        unsigned th = ry + rh - ty < 16 ? ry + rh - ty : 16;

        for (tx = rx; tx < rx + rw && !c->bad; tx += 16) {
            unsigned tw = rx + rw - tx < 16 ? rx + rw - tx : 16;
            const uint8_t *fl = take(c, 1);
            unsigned flags, n, i;

            if (!fl) {
                return;
            }
            flags = *fl;
            if (flags & 0xE0) {
                c->bad = 1;
                return;
            }
            if (flags & 1) {
                for (i = 0; i < tw * th; i++) {
                    fb[(ty + i / tw) * W + tx + i % tw] = read_pixel(c, f);
                }
                continue;
            }
            if (flags & 2) {
                bg = read_pixel(c, f);
            }
            if (flags & 4) {
                fg = read_pixel(c, f);
            }
            fill_rect(fb, tx, ty, tw, th, bg);
            if (flags & 8) {
                const uint8_t *cnt = take(c, 1);

                if (!cnt) {
                    return;
                }
                for (n = 0; n < *cnt; n++) {
                    uint32_t v = (flags & 16) ? read_pixel(c, f) : fg;
                    const uint8_t *xy = take(c, 2);

                    if (!xy) {
                        return;
                    }
                    if ((xy[0] >> 4) + (xy[1] >> 4) + 1 > (int)tw ||
                        (xy[0] & 15) + (xy[1] & 15) + 1 > (int)th) {
                        c->bad = 1;
                        return;
                    }
                    fill_rect(fb, tx + (xy[0] >> 4), ty + (xy[0] & 15),
                              (xy[1] >> 4) + 1, (xy[1] & 15) + 1, v);
                }
            }
        }
    }
}

/* Decodes all of sess.out; 0 when it parses exactly. */
static int decode_all(const pixfmt_t *f, uint32_t *fb, decoded_t *d)
{
    cursor_t c = { sess.out, sess.out_len, 0 };

    memset(d, 0, sizeof *d);
    while (c.left > 0 && !c.bad) {
        const uint8_t *h = take(&c, 1);

        if (*h == 1) {
            const uint8_t *m = take(&c, 5);
            unsigned i;

            if (!m || get16be(m + 1) != 0 || get16be(m + 3) != RFB_PALETTE) {
                return -1;
            }
            for (i = 0; i < RFB_PALETTE; i++) {
                const uint8_t *e = take(&c, 6);

                if (!e) {
                    return -1;
                }
                d->map[i][0] = get16be(e);
                d->map[i][1] = get16be(e + 2);
                d->map[i][2] = get16be(e + 4);
            }
            d->maps++;
        } else if (*h == 0) {
            const uint8_t *m = take(&c, 3);
            unsigned n, i;

            if (!m) {
                return -1;
            }
            n = get16be(m + 1);
            for (i = 0; i < n && !c.bad; i++) {
                const uint8_t *r = take(&c, 12);
                unsigned x, y, w, hh;

                if (!r) {
                    return -1;
                }
                x = get16be(r);
                y = get16be(r + 2);
                w = get16be(r + 4);
                hh = get16be(r + 6);
                if (w == 0 || hh == 0 || x + w > W || y + hh > H ||
                    d->rects >= 2048) {
                    return -1;
                }
                d->rx[d->rects] = x;
                d->ry[d->rects] = y;
                d->rw[d->rects] = w;
                d->rh[d->rects] = hh;
                d->rects++;
                if (get32be(r + 8) == 5) {
                    d->hextile_rects++;
                    decode_hextile(&c, f, fb, x, y, w, hh);
                } else if (get32be(r + 8) == 0) {
                    unsigned px;

                    d->raw_rects++;
                    for (px = 0; px < w * hh; px++) {
                        fb[(y + px / w) * W + x + px % w] = read_pixel(&c, f);
                    }
                } else {
                    return -1;
                }
            }
        } else {
            return -1;
        }
    }
    return c.bad ? -1 : 0;
}

static uint32_t expect_pixel(const pixfmt_t *f, unsigned index)
{
    unsigned c[3], i;
    uint32_t v = 0;

    if (!f->true_colour) {
        return index;
    }
    c[0] = (palette[index] >> 16) & 255;
    c[1] = (palette[index] >> 8) & 255;
    c[2] = palette[index] & 255;
    for (i = 0; i < 3; i++) {
        v |= (uint32_t)((c[i] * f->max[i] + 127) / 255) << f->shift[i];
    }
    return v;
}

static int matches(const pixfmt_t *f, const uint32_t *fb)
{
    unsigned i;

    for (i = 0; i < W * H; i++) {
        if (fb[i] != expect_pixel(f, canvas[i])) {
            return 0;
        }
    }
    return 1;
}

static uint32_t fbuf[W * H];

static void clear_fb(void)
{
    memset(fbuf, 0xAA, sizeof fbuf);
}

/* Requests the whole screen, takes the update and decodes it. */
static int full_update(const pixfmt_t *f, decoded_t *d)
{
    sess.out_len = 0;
    send_request(0, 0, 0, W, H);
    if (!rfb_server_update(sess.server, canvas, palette)) {
        return -1;
    }
    drain();
    return decode_all(f, fbuf, d);
}

static void random_canvas(void)
{
    unsigned i;

    for (i = 0; i < W * H; i++) {
        canvas[i] = (uint8_t)(rnd() % RFB_PALETTE);
    }
}

static void structured_canvas(unsigned kind)
{
    unsigned x, y;

    for (y = 0; y < H; y++) {
        for (x = 0; x < W; x++) {
            unsigned v = 0;

            switch (kind) {
            case 0:
                v = 0;
                break;
            case 1:
                v = ((x / 7) + (y / 5)) % 4;
                break;
            case 2:
                v = (x + y) % RFB_PALETTE;
                break;
            case 3:
                v = (x >= 10 && x < 30 && y >= 3 && y < 20) ? 7 : 2;
                break;
            default:
                v = ((x / 3 + y / 3) & 1) ? 15 : 1;
                break;
            }
            canvas[y * W + x] = (uint8_t)v;
        }
    }
}

static void test_formats(void)
{
    static const pixfmt_t formats[] = {
        { 32, 0, 1, { 255, 255, 255 }, { 16, 8, 0 } },
        { 32, 1, 1, { 255, 255, 255 }, { 16, 8, 0 } },
        { 32, 0, 1, { 255, 255, 255 }, { 0, 8, 16 } },
        { 32, 1, 1, { 255, 255, 255 }, { 24, 16, 8 } },
        { 16, 0, 1, { 31, 63, 31 }, { 11, 5, 0 } },
        { 16, 1, 1, { 31, 63, 31 }, { 11, 5, 0 } },
        { 16, 0, 1, { 15, 15, 15 }, { 8, 4, 0 } },
        { 8, 0, 1, { 7, 7, 3 }, { 0, 3, 6 } },
        { 8, 1, 1, { 3, 3, 3 }, { 4, 2, 0 } },
        { 32, 0, 1, { 1000, 2000, 3000 }, { 20, 10, 0 } },
    };
    unsigned f, canvases, enc;

    for (f = 0; f < sizeof formats / sizeof formats[0]; f++) {
        for (enc = 0; enc < 3; enc++) {
            for (canvases = 0; canvases < 8; canvases++) {
                decoded_t d;
                int32_t list[3] = { 5, 0, -223 };

                CHECK(handshake(8, NULL, 0, "") == 0);
                send_pixel_format(&formats[f]);
                if (enc == 0) {
                    list[0] = 0;
                    send_encodings(list, 1);
                } else if (enc == 1) {
                    send_encodings(list, 3);
                }
                if (canvases < 3) {
                    random_canvas();
                } else {
                    structured_canvas(canvases - 3);
                }
                clear_fb();
                CHECK(full_update(&formats[f], &d) == 0);
                CHECK(matches(&formats[f], fbuf));
                CHECK(enc == 1 ? d.raw_rects == 0 : d.hextile_rects == 0);
                conn_close();
            }
        }
    }
}

static void test_known_pixels(void)
{
    static const pixfmt_t f565 = { 16, 0, 1, { 31, 63, 31 }, { 11, 5, 0 } };
    decoded_t d;
    int32_t raw = 0;

    palette[3] = 0xFF8040;
    CHECK(expect_pixel(&f565, 3) == 0xFC08);
    CHECK(handshake(8, NULL, 0, "") == 0);
    send_encodings(&raw, 1);
    send_pixel_format(&f565);
    memset(canvas, 3, sizeof canvas);
    CHECK(full_update(&f565, &d) == 0);
    CHECK(d.raw_rects == 3 && d.rw[0] == W && d.rh[0] == 16);
    {
        size_t at = 4 + 12;

        CHECK(sess.out[at] == 0x08 && sess.out[at + 1] == 0xFC);
    }
    conn_close();
    init_palette();
}

static void test_incremental(void)
{
    decoded_t d;
    size_t full;
    int32_t hextile = 5;

    CHECK(handshake(8, NULL, 0, "") == 0);
    send_encodings(&hextile, 1);
    structured_canvas(3);
    CHECK(full_update(&fmt_rgb32, &d) == 0);
    CHECK(matches(&fmt_rgb32, fbuf));
    /* One rectangle per tile row, the tiles of a row merged. */
    CHECK(d.rects == 3 && d.rx[0] == 0 && d.rw[0] == W && d.rh[0] == 16);
    CHECK(d.rh[2] == 5);
    full = sess.out_len;
    CHECK(full < (size_t)W * H);

    /* Nothing changed: no update, request stays queued. */
    sess.out_len = 0;
    send_request(1, 0, 0, W, H);
    CHECK(rfb_server_update(sess.server, canvas, palette) == 0);
    CHECK(sess.out_len == 0);

    /* One tile changes. */
    canvas[20 * W + 33] = 9;
    CHECK(rfb_server_update(sess.server, canvas, palette) == 1);
    /* Output pending: no second update. */
    CHECK(rfb_server_update(sess.server, canvas, palette) == 0);
    drain();
    CHECK(decode_all(&fmt_rgb32, fbuf, &d) == 0);
    CHECK(d.rects == 1 && d.rx[0] == 32 && d.ry[0] == 16 && d.rw[0] == 16 &&
          d.rh[0] == 16);
    CHECK(matches(&fmt_rgb32, fbuf));

    /* Two adjacent tiles merge, a distant one stays apart. */
    canvas[1 * W + 1] = 5;
    canvas[1 * W + 17] = 6;
    canvas[1 * W + 49] = 7;
    canvas[35 * W + 2] = 8;
    sess.out_len = 0;
    send_request(1, 0, 0, W, H);
    CHECK(rfb_server_update(sess.server, canvas, palette) == 1);
    drain();
    CHECK(decode_all(&fmt_rgb32, fbuf, &d) == 0);
    CHECK(d.rects == 3);
    CHECK(d.rx[0] == 0 && d.rw[0] == 32 && d.ry[0] == 0);
    CHECK(d.rx[1] == 48 && d.rw[1] == 2);
    CHECK(d.rx[2] == 0 && d.ry[2] == 32 && d.rw[2] == 16 && d.rh[2] == 5);
    CHECK(matches(&fmt_rgb32, fbuf));

    /* A request for a region sends only tiles within it. */
    canvas[1 * W + 1] = 10;
    canvas[35 * W + 2] = 11;
    sess.out_len = 0;
    send_request(1, 0, 32, W, 5);
    CHECK(rfb_server_update(sess.server, canvas, palette) == 1);
    drain();
    CHECK(decode_all(&fmt_rgb32, fbuf, &d) == 0);
    CHECK(d.rects == 1 && d.ry[0] == 32);

    /* A non-incremental request resends the region unchanged. */
    sess.out_len = 0;
    send_request(0, 17, 17, 1, 1);
    CHECK(rfb_server_update(sess.server, canvas, palette) == 1);
    drain();
    CHECK(decode_all(&fmt_rgb32, fbuf, &d) == 0);
    CHECK(d.rects == 1 && d.rx[0] == 16 && d.ry[0] == 16 && d.rw[0] == 16);

    /* A palette change resends everything. */
    sess.out_len = 0;
    send_request(1, 0, 0, W, H);
    palette[7] ^= 0x010101;
    CHECK(rfb_server_update(sess.server, canvas, palette) == 1);
    drain();
    clear_fb();
    CHECK(decode_all(&fmt_rgb32, fbuf, &d) == 0);
    CHECK(d.rects == 3);
    CHECK(matches(&fmt_rgb32, fbuf));
    conn_close();
    init_palette();
}

static void test_callbacks(void)
{
    uint8_t cut[8 + 3000], small[8 + 5] = { 6, 0, 0, 0, 0, 0, 0, 5 };
    unsigned i;

    CHECK(handshake(8, NULL, 0, "") == 0);
    send_key(0xFF0D, 1);
    send_key(0xFF0D, 0);
    send_key('a', 1);
    CHECK(sess.nkeys == 3);
    CHECK(sess.keys[0] == 0xFF0D && sess.key_down[0] == 1);
    CHECK(sess.keys[1] == 0xFF0D && sess.key_down[1] == 0);
    CHECK(sess.keys[2] == 'a' && sess.key_down[2] == 1);
    {
        uint8_t ptr[6] = { 5, 1, 0, 3, 0, 4 };

        CHECK(feed(ptr, 6) == 0);
        CHECK(sess.npointer == 1 && sess.pbuttons == 1 && sess.px == 3 &&
              sess.py == 4);
    }
    memcpy(small + 8, "hello", 5);
    CHECK(feed_slowly(small, sizeof small) == 0);
    CHECK(sess.ntext == 1 && sess.text_len == 5 &&
          memcmp(sess.text, "hello", 5) == 0);

    memset(cut, 0, 8);
    cut[0] = 6;
    put32be(cut + 4, 3000);
    for (i = 0; i < 3000; i++) {
        cut[8 + i] = (uint8_t)('a' + i % 26);
    }
    CHECK(feed(cut, 8 + 1000) == 0);
    CHECK(sess.ntext == 1);
    CHECK(feed(cut + 1008, 2000) == 0);
    CHECK(sess.ntext == 2 && sess.text_len == 1024);
    CHECK(memcmp(sess.text, cut + 8, 1024) == 0);
    /* The stream stays in step after a skipped tail. */
    send_key('z', 1);
    CHECK(sess.nkeys == 4 && sess.keys[3] == 'z');
    {
        uint8_t empty[8] = { 6 };

        CHECK(feed(empty, 8) == 0);
        CHECK(sess.ntext == 3 && sess.text_len == 0);
    }
    conn_close();
}

static void test_byte_at_a_time(void)
{
    decoded_t d;

    CHECK(handshake(8, NULL, 1, "") == 0);
    {
        uint8_t m[20 + 12 + 10 + 8], *p = m;
        static const uint8_t setpf[20] = {
            0, 0, 0, 0, 32, 24, 0, 1, 0, 255, 0, 255, 0, 255, 16, 8, 0,
            0, 0, 0
        };
        static const uint8_t setenc[12] = { 2, 0, 0, 2, 0, 0, 0, 5, 0, 0, 0,
                                            0 };
        static const uint8_t req[10] = { 3, 0, 0, 0, 0, 0, 0, W, 0, H };
        static const uint8_t key[8] = { 4, 1, 0, 0, 0, 0, 0, 'x' };

        memcpy(p, setpf, 20);
        p += 20;
        memcpy(p, setenc, 12);
        p += 12;
        memcpy(p, req, 10);
        p += 10;
        memcpy(p, key, 8);
        CHECK(feed_slowly(m, sizeof m) == 0);
        CHECK(sess.nkeys == 1 && sess.keys[0] == 'x');
        random_canvas();
        sess.out_len = 0;
        CHECK(rfb_server_update(sess.server, canvas, palette) == 1);
        drain();
        clear_fb();
        CHECK(decode_all(&fmt_rgb32, fbuf, &d) == 0);
        CHECK(matches(&fmt_rgb32, fbuf));
        CHECK(d.hextile_rects == (int)d.rects);
    }
    conn_close();
}

static void test_colour_map(void)
{
    pixfmt_t cm = { 8, 0, 0, { 0, 0, 0 }, { 0, 0, 0 } };
    decoded_t d;
    unsigned i;

    CHECK(handshake(8, NULL, 0, "") == 0);
    send_pixel_format(&cm);
    random_canvas();
    clear_fb();
    CHECK(full_update(&cm, &d) == 0);
    CHECK(d.maps == 1);
    for (i = 0; i < RFB_PALETTE; i++) {
        CHECK(d.map[i][0] == ((palette[i] >> 16) & 255) * 257);
        CHECK(d.map[i][1] == ((palette[i] >> 8) & 255) * 257);
        CHECK(d.map[i][2] == (palette[i] & 255) * 257);
    }
    CHECK(matches(&cm, fbuf));

    /* An unchanged palette sends no map; a changed one sends it again. */
    canvas[0] ^= 1;
    sess.out_len = 0;
    send_request(1, 0, 0, W, H);
    CHECK(rfb_server_update(sess.server, canvas, palette) == 1);
    drain();
    CHECK(decode_all(&cm, fbuf, &d) == 0 && d.maps == 0 && d.rects == 1);
    palette[2] = 0x123456;
    sess.out_len = 0;
    send_request(1, 0, 0, W, H);
    CHECK(rfb_server_update(sess.server, canvas, palette) == 1);
    drain();
    CHECK(decode_all(&cm, fbuf, &d) == 0 && d.maps == 1);
    CHECK(d.map[2][0] == 0x12 * 257 && matches(&cm, fbuf));
    conn_close();
    init_palette();
}

static void test_bad_input(void)
{
    uint8_t pf[20] = { 0 };

    CHECK(handshake(8, NULL, 0, "") == 0);
    pf[4] = 24;
    pf[7] = 1;
    pf[9] = pf[11] = pf[13] = 255;
    CHECK(feed(pf, 20) == -1);
    conn_close();

    CHECK(handshake(8, NULL, 0, "") == 0);
    pf[4] = 32;
    pf[9] = 0;
    CHECK(feed(pf, 20) == -1);
    conn_close();

    /* No update before the client asks, or before the handshake ends. */
    conn_open(NULL);
    drain();
    CHECK(rfb_server_update(sess.server, canvas, palette) == 0);
    conn_close();
    CHECK(handshake(8, NULL, 0, "") == 0);
    sess.out_len = 0;
    CHECK(rfb_server_update(sess.server, canvas, palette) == 0);
    CHECK(sess.out_len == 0);
    conn_close();
}

static void test_worst_case_size(void)
{
    /* Every tile differs from its neighbours and uses many colours: the
     * output must stay within the buffer. */
    decoded_t d;
    unsigned f;
    static const pixfmt_t formats[] = {
        { 32, 0, 1, { 255, 255, 255 }, { 16, 8, 0 } },
        { 16, 0, 1, { 31, 63, 31 }, { 11, 5, 0 } },
    };

    for (f = 0; f < 2; f++) {
        CHECK(handshake(8, NULL, 0, "") == 0);
        send_pixel_format(&formats[f]);
        random_canvas();
        CHECK(full_update(&formats[f], &d) == 0);
        CHECK(matches(&formats[f], fbuf));
        CHECK(sess.out_len < (size_t)W * H * 4 + 1024);
        conn_close();
    }
}

int main(void)
{
    init_palette();
    test_handshakes();
    test_random_challenge();
    test_wrong_password();
    test_bad_version_and_type();
    test_formats();
    test_known_pixels();
    test_incremental();
    test_callbacks();
    test_byte_at_a_time();
    test_colour_map();
    test_bad_input();
    test_worst_case_size();
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("rfb tests passed\n");
    return 0;
}

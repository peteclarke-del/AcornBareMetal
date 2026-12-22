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
    sess.nkeys = sess.ntext = 0;
    sess.text_len = 0;
    sess.out_len = 0;
    sess.server = rfb_server_create(W, H, "test");
    rfb_server_set_password(sess.server, password);
    rfb_server_set_handlers(sess.server, on_key, on_text, &sess);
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
            CHECK(feed(bad, 16) == -1);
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

static void send_key(uint32_t keysym, int down)
{
    uint8_t m[8] = { 4, (uint8_t)down, 0, 0 };

    put32be(m + 4, keysym);
    CHECK(feed(m, 8) == 0);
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

int main(void)
{
    init_palette();
    test_handshakes();
    test_random_challenge();
    test_wrong_password();
    test_bad_version_and_type();
    test_callbacks();
    test_bad_input();
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("rfb tests passed\n");
    return 0;
}

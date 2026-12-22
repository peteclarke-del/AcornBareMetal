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

int main(void)
{
    test_handshakes();
    test_random_challenge();
    test_wrong_password();
    test_bad_version_and_type();
    if (failures) {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("rfb tests passed\n");
    return 0;
}

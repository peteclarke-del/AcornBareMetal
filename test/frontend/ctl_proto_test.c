#include "ctl_proto.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                     \
    do                                                                  \
    {                                                                   \
        if (!(cond))                                                    \
        {                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                 \
        }                                                               \
    } while (0)

static void info(void *user, ctl_info_t *out)
{
    (void)user;
    out->machine = "modelb";
    out->fw = "v1";
    out->caps = "debug,files";
}

static const ctl_ops_t ops = {info};

/* Feeds text, returns the reply drained from the connection. */
static char reply[CTL_OUT_SIZE + 1];

static const char *talk(ctl_proto_t *p, const char *text)
{
    size_t len = strlen(text);
    size_t used = 0;
    size_t n;
    const uint8_t *out;

    reply[0] = '\0';
    used = ctl_proto_receive(p, (const uint8_t *)text, len);
    out = ctl_proto_pending(p, &n);
    memcpy(reply, out, n);
    reply[n] = '\0';
    ctl_proto_sent(p, n);
    CHECK(used == len);
    return reply;
}

static void test_tokenize(void)
{
    char a[] = "  peek  8000   16 ";
    char b[] = "put \"my file.bas\" 12";
    char c[] = "put \"a\\\"b\" x";
    char d[] = "say \"open";
    char e[] = "1 2 3 4 5";
    char *v[4];

    CHECK(ctl_tokenize(a, v, 4) == 3 && strcmp(v[0], "peek") == 0 &&
          strcmp(v[2], "16") == 0);
    CHECK(ctl_tokenize(b, v, 4) == 3 && strcmp(v[1], "my file.bas") == 0);
    CHECK(ctl_tokenize(c, v, 4) == 3 && strcmp(v[1], "a\"b") == 0);
    CHECK(ctl_tokenize(d, v, 4) == -1);
    CHECK(ctl_tokenize(e, v, 4) == -1);
    CHECK(ctl_streq("HeLLo", "hello") && !ctl_streq("hell", "hello"));
}

static void test_framing(void)
{
    ctl_proto_t p;
    char big[400];

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(strcmp(talk(&p, "ping\n"), "ok\n") == 0);
    CHECK(strcmp(talk(&p, "PING\r\n"), "ok\n") == 0);
    CHECK(strcmp(talk(&p, "\n\r\n  \n"), "") == 0);
    CHECK(strcmp(talk(&p, "ping\nping\n"), "ok\nok\n") == 0);
    /* A line in pieces. */
    CHECK(strcmp(talk(&p, "pi"), "") == 0);
    CHECK(strcmp(talk(&p, "ng\n"), "ok\n") == 0);
    CHECK(strcmp(talk(&p, "nosuch\n"), "err 1 unknown command\n") == 0);
    /* A long line is refused whole and the next line still works. */
    memset(big, 'a', sizeof big - 2);
    big[sizeof big - 2] = '\n';
    big[sizeof big - 1] = '\0';
    CHECK(strcmp(talk(&p, big), "err 4 line too long\n") == 0);
    CHECK(strcmp(talk(&p, "ping\n"), "ok\n") == 0);
    CHECK(strncmp(talk(&p, "say \"open\n"), "err 2", 5) == 0);
}

static void test_session(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(strcmp(talk(&p, "hello\n"),
                 "ok name=acorn-pi proto=1 fw=v1 machine=modelb cpu=6502 "
                 "auth=open caps=debug,files\n") == 0);
    CHECK(strcmp(talk(&p, "events on\n"), "ok\n") == 0 && p.events == 1);
    CHECK(strcmp(talk(&p, "events off\n"), "ok\n") == 0 && p.events == 0);
    CHECK(strncmp(talk(&p, "events\n"), "err 2", 5) == 0);
    CHECK(!ctl_proto_done(&p));
    CHECK(strcmp(talk(&p, "quit\n"), "ok\n") == 0);
    CHECK(ctl_proto_done(&p));
}

static void test_login(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 1,
                   "00112233445566778899aabbccddeeff");
    CHECK(strcmp(talk(&p, "hello\n"),
                 "ok name=acorn-pi proto=1 fw=v1 auth=required "
                 "nonce=00112233445566778899aabbccddeeff\n") == 0);
    CHECK(strcmp(talk(&p, "events on\n"), "err 11 auth required\n") == 0);
    CHECK(strcmp(talk(&p, "ping\n"), "ok\n") == 0);
    p.authed = 1;
    CHECK(strcmp(talk(&p, "events on\n"), "ok\n") == 0);
}

/* A reader that stops sending makes the connection stop reading. */
static void test_backpressure(void)
{
    ctl_proto_t p;
    char text[1100];
    size_t used = 0;
    size_t total;
    size_t pending;
    int rounds = 0;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    text[0] = '\0';
    for (int i = 0; i < 200; i++)
    {
        strcat(text, "ping\n");
    }
    total = strlen(text);
    while (used < total && rounds < 1000)
    {
        used += ctl_proto_receive(&p, (const uint8_t *)text + used,
                                  total - used);
        ctl_proto_pending(&p, &pending);
        CHECK(pending <= CTL_OUT_SIZE);
        ctl_proto_sent(&p, pending > 100 ? 100 : pending);
        rounds++;
    }
    CHECK(used == total);
}

int main(void)
{
    test_tokenize();
    test_framing();
    test_session();
    test_login();
    test_backpressure();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("ctl proto tests passed\n");
    return 0;
}

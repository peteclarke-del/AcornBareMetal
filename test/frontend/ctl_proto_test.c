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

static uint8_t mem[65536];
static char last_key[32];
static int last_down = -1;
static uint16_t watch_addr, watch_len;
static int watch_rom;
static char shot_path[64];

static int m_regs(void *user, ctl_regs_t *r)
{
    (void)user;
    r->pc = 0xE1A2;
    r->a = 0x0A;
    r->x = 0xFF;
    r->y = 0;
    r->s = 0xF3;
    r->p = 0x24;
    r->cycles = 123456789012ull;
    r->rom = 12;
    return 0;
}

static acorn_space_t seen_space;
static int seen_bank;
static uint32_t seen_addr;

static int m_peek(void *user, acorn_space_t space, int bank, uint32_t addr,
                  uint8_t *out, size_t len)
{
    (void)user;
    seen_space = space;
    seen_bank = bank;
    seen_addr = addr;
    if (space == ACORN_SPACE_MOS && addr + len > 0x4000)
    {
        return CTL_E_ADDR;
    }
    if (addr + len > sizeof mem)
    {
        return CTL_E_ADDR;
    }
    memcpy(out, mem + addr, len);
    return 0;
}

static int m_poke(void *user, acorn_space_t space, int bank, uint32_t addr,
                  const uint8_t *in, size_t len)
{
    (void)user;
    (void)space;
    (void)bank;
    if (addr + len > sizeof mem)
    {
        return CTL_E_ADDR;
    }
    memcpy(mem + addr, in, len);
    return 0;
}

static int m_key(void *user, const char *name, int down)
{
    (void)user;
    snprintf(last_key, sizeof last_key, "%s", name);
    last_down = down;
    return 0;
}

static int m_watch_set(void *user, uint16_t addr, uint16_t len, int rom)
{
    (void)user;
    watch_addr = addr;
    watch_len = len;
    watch_rom = rom;
    return 0;
}

static int m_watched(void *user, ctl_watch_hit_t *out, uint32_t *total)
{
    (void)user;
    out[0] = (ctl_watch_hit_t){0x0070, 0xC003, 0x01};
    out[1] = (ctl_watch_hit_t){0x0071, 0xC9A0, 0xFF};
    *total = 12;
    return 2;
}

static int m_shot(void *user, const char *path)
{
    (void)user;
    snprintf(shot_path, sizeof shot_path, "%s", path);
    return 0;
}

static const ctl_ops_t ops = {info,  m_regs,      m_peek, m_poke,
                              m_key, m_watch_set, m_watched, m_shot};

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
/* The Elkulator replies, byte for byte. */
static void test_elkulator(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(strcmp(talk(&p, "regs\n"), "E1A2 0A FF 00 F3\n") == 0);
    CHECK(strcmp(talk(&p, "regs full\n"),
                 "ok pc=E1A2 a=0A x=FF y=00 s=F3 p=24 cycles=123456789012 "
                 "rom=12\n") == 0);
    CHECK(strcmp(talk(&p, "poke 1000 DE AD be\n"), "ok\n") == 0);
    CHECK(strcmp(talk(&p, "peek 1000 4\n"), "DEADBE00\n") == 0);
    CHECK(strcmp(talk(&p, "poke &2000 0102 03\n"), "ok\n") == 0);
    CHECK(strcmp(talk(&p, "peek $2000 3\n"), "010203\n") == 0);
    CHECK(strcmp(talk(&p, "peek 0x2001 2\n"), "0203\n") == 0);
    CHECK(strcmp(talk(&p, "peek ram:2001 1\n"), "02\n") == 0);
    CHECK(strcmp(talk(&p, "peek rom3:0 1\n"), "00\n") == 0);
    CHECK(strcmp(talk(&p, "peek @3:8123 1\n"), "00\n") == 0);
    CHECK(seen_space == ACORN_SPACE_ROM && seen_bank == 3 && seen_addr == 0x123);
    CHECK(strcmp(talk(&p, "peek @3:C000 1\n"), "00\n") == 0);
    CHECK(seen_space == ACORN_SPACE_CPU && seen_bank == 0 && seen_addr == 0xC000);
    CHECK(strcmp(talk(&p, "peek mos:4000 1\n"), "err 3 bad address or space\n") == 0);
    CHECK(strcmp(talk(&p, "peek rom16:0 1\n"), "err 8 no such bank\n") == 0);
    CHECK(strcmp(talk(&p, "peek zz 1\n"), "err 3 bad address or space\n") == 0);
    CHECK(strcmp(talk(&p, "peek 0 4097\n"), "err 4 too long\n") == 0);
    CHECK(strncmp(talk(&p, "peek 0\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "peek 0 0\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "poke 0\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "poke 0 123\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "poke 0 100 5\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "poke 0 zz\n"), "err 2", 5) == 0);
    CHECK(strcmp(talk(&p, "watch 70\n"), "ok\n") == 0);
    CHECK(watch_addr == 0x70 && watch_len == 1 && watch_rom == 0);
    CHECK(strcmp(talk(&p, "watch 2000 16 rom\n"), "ok\n") == 0);
    CHECK(watch_addr == 0x2000 && watch_len == 16 && watch_rom == 1);
    CHECK(strcmp(talk(&p, "watch 70 rom\n"), "ok\n") == 0 && watch_rom == 1);
    CHECK(strncmp(talk(&p, "watch\n"), "err 2", 5) == 0);
    CHECK(strcmp(talk(&p, "watched\n"), "12 0070:C003:01 0071:C9A0:FF\n") == 0);
    CHECK(strcmp(talk(&p, "key 1 1\n"), "ok\n") == 0);
    CHECK(strcmp(last_key, "a") == 0 && last_down == 1);
    CHECK(strcmp(talk(&p, "key 67 0\n"), "ok\n") == 0);
    CHECK(strcmp(last_key, "return") == 0 && last_down == 0);
    CHECK(strcmp(talk(&p, "key 47 1\n"), "ok\n") == 0 && strcmp(last_key, "f1") == 0);
    CHECK(strcmp(talk(&p, "key 28 1\n"), "ok\n") == 0 && strcmp(last_key, "1") == 0);
    CHECK(strcmp(talk(&p, "key SHIFT 1\n"), "ok\n") == 0 && strcmp(last_key, "shift") == 0);
    CHECK(strncmp(talk(&p, "key 9999 1\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "key 1 2\n"), "err 2", 5) == 0);
    CHECK(strcmp(talk(&p, "shot /shots/a.bmp\n"), "ok\n") == 0);
    CHECK(strcmp(shot_path, "/shots/a.bmp") == 0);
    CHECK(strcmp(talk(&p, "status\n"),
                 "ok model=modelb state=running pc=E1A2 fields=0\n") == 0);
}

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
    test_elkulator();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("ctl proto tests passed\n");
    return 0;
}

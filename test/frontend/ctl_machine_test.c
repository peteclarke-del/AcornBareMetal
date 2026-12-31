#include "ctl_talk.h"

#include "acorn_hw.h"

/* The machine commands over a mock machine: registers, memory search, keys by
 * name and by Elkulator code, joystick, clock, watch, hardware registers and
 * the health line. */

static uint8_t mem[65536];
static char last_key[32];
static int last_down;
static int joy_port = -9, joy_release = -9;
static joy_stick_t joy_seen;
static unsigned rtc_set_to[6];
static int rtc_fail;
static int peek_calls;
static uint16_t watch_addr, watch_len;
static int watch_rom;
static char shot_name[64];
static int hw_n = 3;
static const char *hw_group;

static void info(void *user, ctl_info_t *out)
{
    (void)user;
    out->machine = "modelb";
    out->build = "b7";
    out->paused = 1;
}

static int m_regs(void *user, ctl_regs_t *r)
{
    (void)user;
    memset(r, 0, sizeof *r);
    r->pc = 0xC123;
    r->a = 1;
    r->x = 2;
    r->y = 3;
    r->s = 0xFD;
    r->p = 0x34;
    r->cycles = 5000000000ull;
    r->rom = 7;
    return 0;
}

static int m_health(void *user, ctl_health_t *h)
{
    (void)user;
    memset(h, 0, sizeof *h);
    h->fields = 250;
    h->busiest_us = 12345;
    h->late_us = 7;
    h->throttled = 0x50000;
    h->pages = 2;
    h->vsync = 1;
    h->swaps = 1234;
    h->shown_twice = 5;
    h->dropped = 2;
    h->vsync_period_us = 19999;
    h->swap_latency_max_us = 17500;
    return 0;
}

static int m_peek(void *user, acorn_space_t space, int bank, uint32_t addr,
                  uint8_t *out, size_t len)
{
    (void)user;
    (void)space;
    (void)bank;
    peek_calls++;
    if (addr + len > sizeof mem)
        return CTL_E_ADDR;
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
        return CTL_E_ADDR;
    memcpy(mem + addr, in, len);
    return 0;
}

static int m_key(void *user, const char *name, int down)
{
    (void)user;
    snprintf(last_key, sizeof last_key, "%s", name);
    last_down = down;
    return strcmp(name, "bogus") == 0 ? CTL_E_ARG : 0;
}

static int m_joy(void *user, int port, int release, const joy_stick_t *s)
{
    (void)user;
    joy_port = port;
    joy_release = release;
    joy_seen = *s;
    return 0;
}

static int m_rtc_get(void *user, unsigned f[6])
{
    (void)user;
    f[0] = 2024; f[1] = 2; f[2] = 29; f[3] = 13; f[4] = 5; f[5] = 9;
    return rtc_fail;
}

static int m_rtc_set(void *user, const unsigned f[6])
{
    (void)user;
    memcpy(rtc_set_to, f, sizeof rtc_set_to);
    return rtc_fail;
}

static int m_watch_set(void *user, uint16_t addr, uint16_t len, int rom)
{
    (void)user;
    watch_addr = addr;
    watch_len = len;
    watch_rom = rom;
    return 0;
}

static int m_watched(void *user, ctl_watch_hit_t *hits, uint32_t *total)
{
    (void)user;
    hits[0].addr = 0x70;
    hits[0].pc = 0xC000;
    hits[0].value = 0xAB;
    hits[1].addr = 0x71;
    hits[1].pc = 0xC002;
    hits[1].value = 0x01;
    *total = 12;
    return 2;
}

static int m_shot(void *user, const char *name)
{
    (void)user;
    snprintf(shot_name, sizeof shot_name, "%s", name);
    return 0;
}

static int m_hw(void *user, const char *group, acorn_hw_reg_t *out)
{
    int n = 0;

    (void)user;
    hw_group = group;
    if (hw_n < 0)
        return hw_n;
    for (int i = 0; i < hw_n; i++)
        n = acorn_hw_add(out, n, group != NULL ? group : "via", "ifr", 0x80u + (unsigned)i);
    return n;
}

static int media_health(void *user, ctl_describe_emit_t emit, void *ctx)
{
    (void)user;
    emit(ctx, "tape", "ok");
    return 0;
}

static const ctl_media_ops_t media = {.health = media_health};
static const ctl_ops_t ops = {.info = info,
                              .regs = m_regs,
                              .health = m_health,
                              .peek = m_peek,
                              .poke = m_poke,
                              .key = m_key,
                              .joy = m_joy,
                              .rtc_get = m_rtc_get,
                              .rtc_set = m_rtc_set,
                              .watch_set = m_watch_set,
                              .watched = m_watched,
                              .shot = m_shot,
                              .hw_state = m_hw,
                              .media = &media};
static const ctl_ops_t bare = {.info = info};

#define PREFIX(p, text, pre) (strncmp(ctl_talk((p), (text)), (pre), strlen(pre)) == 0)
#define EXACT(p, text, want) (strcmp(ctl_talk((p), (text)), (want)) == 0)

static void test_status_regs_health(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(EXACT(&p, "status\n", "ok model=modelb state=paused pc=C123 fields=0\n"));
    CHECK(EXACT(&p, "regs\n", "C123 01 02 03 FD\n"));
    CHECK(EXACT(&p, "regs full\n",
                "ok pc=C123 a=01 x=02 y=03 s=FD p=34 cycles=5000000000 rom=7\n"));
    CHECK(PREFIX(&p, "regs part\n", "err 2 regs [full]"));
    CHECK(PREFIX(&p, "regs full x\n", "err 2"));

    /* The microsecond figures print as milliseconds with two decimals. */
    CHECK(strstr(ctl_talk(&p, "health\n"),
                 "busiest_ms=12.34 late_ms=0.00 ") != NULL);
    CHECK(strstr(ctl_talk(&p, "health\n"), "throttled=0x50000") != NULL);
    CHECK(strstr(ctl_talk(&p, "health\n"),
                 " pages=2 sync=vsync swaps=1234 shown_twice=5 dropped=2 "
                 "vsync_period_us=19999 swap_latency_max_us=17500 build=b7 "
                 "tape=ok\n") != NULL);
    CHECK(PREFIX(&p, "health x\n", "err 2 health"));

    ctl_proto_init(&p, &bare, NULL, 0, NULL);
    CHECK(PREFIX(&p, "status\n", "ok model=modelb state=paused pc=0000"));
    CHECK(PREFIX(&p, "regs\n", "err 12"));
    CHECK(PREFIX(&p, "health\n", "err 12"));
    CHECK(PREFIX(&p, "peek 0 1\n", "err 12"));
    CHECK(PREFIX(&p, "poke 0 1\n", "err 12"));
    CHECK(PREFIX(&p, "find 0 8 00\n", "err 12"));
    CHECK(PREFIX(&p, "watch 70\n", "err 12"));
    CHECK(PREFIX(&p, "watched\n", "err 12"));
    CHECK(PREFIX(&p, "key a 1\n", "err 12"));
    CHECK(PREFIX(&p, "joy 1 off\n", "err 12"));
    CHECK(PREFIX(&p, "rtc\n", "err 12"));
    CHECK(PREFIX(&p, "rtc set 2024-01-02 03:04:05\n", "err 12"));
    CHECK(PREFIX(&p, "hw\n", "err 12"));
    CHECK(PREFIX(&p, "shot x\n", "err 13"));
}

static void test_peek_poke(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    memset(mem, 0, sizeof mem);
    CHECK(EXACT(&p, "poke 2000 DE AD be ef\n", "ok\n"));
    CHECK(mem[0x2000] == 0xDE && mem[0x2003] == 0xEF);
    CHECK(EXACT(&p, "poke 2010 0102FF\n", "ok\n"));
    CHECK(mem[0x2010] == 1 && mem[0x2011] == 2 && mem[0x2012] == 0xFF);
    CHECK(EXACT(&p, "poke 2020 7 A\n", "ok\n"));
    CHECK(mem[0x2020] == 7 && mem[0x2021] == 0x0A);
    CHECK(EXACT(&p, "peek 2000 4\n", "DEADBEEF\n"));
    CHECK(PREFIX(&p, "peek 2000\n", "err 2 peek ADDR LEN"));
    CHECK(PREFIX(&p, "peek 2000 0\n", "err 2"));
    CHECK(PREFIX(&p, "peek 2000 5000\n", "err 4"));
    CHECK(PREFIX(&p, "peek 2000 x\n", "err 2"));
    CHECK(PREFIX(&p, "peek zz 4\n", "err 3"));
    CHECK(PREFIX(&p, "peek FFFE 8\n", "err 3"));
    /* A failed peek leaves nothing half written to the reply. */
    CHECK(strchr(talk_reply, '\n') == talk_reply + strlen(talk_reply) - 1);

    CHECK(PREFIX(&p, "poke 2000\n", "err 2 poke ADDR HEX"));
    CHECK(PREFIX(&p, "poke 2000 123\n", "err 2 odd hex digits"));
    CHECK(PREFIX(&p, "poke 2000 GG\n", "err 2 bad byte"));
    CHECK(PREFIX(&p, "poke 2000 &1\n", "err 2 bad byte"));
    CHECK(PREFIX(&p, "poke FFFF 01 02\n", "err 3"));
    {
        char big[400] = "poke 2000 ";

        /* 121 bytes in one word: one more than a poke takes. */
        for (int i = 0; i < 121; i++)
            strcat(big, "AA");
        strcat(big, "\n");
        CHECK(PREFIX(&p, big, "err 2"));
    }
}

static void test_find(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    memset(mem, 0, sizeof mem);
    mem[0x3000] = 0xCA; mem[0x3001] = 0xFE;
    mem[0x3100] = 0xCA; mem[0x3101] = 0xFE;
    /* Straddles the 4 KB pass boundary at 4000. */
    mem[0x3FFF] = 0xCA; mem[0x4000] = 0xFE;
    CHECK(EXACT(&p, "find 3000 4098 CAFE\n", "ok 3 3000 3100 3FFF\n"));
    CHECK(EXACT(&p, "find 3000 100 CAFE\n", "ok 1 3000\n"));
    CHECK(EXACT(&p, "find 3000 100 cafe\n", "ok 1 3000\n"));
    CHECK(EXACT(&p, "find 3000 100 BEEF\n", "ok 0\n"));
    /* A pattern runs to the last byte of the range, not past it. */
    CHECK(EXACT(&p, "find 3001 2 CAFE\n", "ok 0\n"));
    CHECK(EXACT(&p, "find 3000 2 CAFE\n", "ok 1 3000\n"));
    /* Only the first 16 hits are reported. */
    memset(mem + 0x5000, 0x11, 100);
    CHECK(EXACT(&p, "find 5000 100 11\n",
                "ok 16 5000 5001 5002 5003 5004 5005 5006 5007 5008 5009 500A "
                "500B 500C 500D 500E 500F\n"));
    /* A search over several passes reaches the end of a long range. */
    mem[0x9005] = 0x77; mem[0x9006] = 0x88;
    CHECK(EXACT(&p, "find 2000 32768 7788\n", "ok 1 9005\n"));
    CHECK(PREFIX(&p, "find 3000 100\n", "err 2 find ADDR LEN HEXBYTES"));
    CHECK(PREFIX(&p, "find 3000 0 CA\n", "err 2"));
    CHECK(PREFIX(&p, "find 3000 100 C\n", "err 2"));
    CHECK(PREFIX(&p, "find 3000 100 \"\"\n", "err 2"));
    CHECK(PREFIX(&p, "find 3000 100 ZZ\n", "err 2 bad byte"));
    CHECK(PREFIX(&p, "find 3000 100 0x\n", "err 2 bad byte"));
    CHECK(PREFIX(&p, "find 3000 70000 CA\n", "err 4"));
    CHECK(PREFIX(&p, "find qq 100 CA\n", "err 3"));
    CHECK(PREFIX(&p, "find FF00 512 CA\n", "err 3"));
    {
        char longpat[160] = "find 3000 100 ";

        for (int i = 0; i < 33; i++)
            strcat(longpat, "AB");
        strcat(longpat, "\n");
        CHECK(PREFIX(&p, longpat, "err 2"));
    }
}

static void test_keys(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(EXACT(&p, "key a 1\n", "ok\n"));
    CHECK(strcmp(last_key, "a") == 0 && last_down == 1);
    CHECK(EXACT(&p, "key RETURN 0\n", "ok\n"));
    CHECK(strcmp(last_key, "return") == 0 && last_down == 0);
    /* Elkulator codes: 1 to 26 are a to z, 27 to 36 the digits, 47 to 58 the
     * function keys, and the rest are named. */
    static const struct { const char *cmd; const char *name; } codes[] = {
        {"key 1 1\n", "a"},      {"key 26 1\n", "z"},    {"key 27 1\n", "0"},
        {"key 36 1\n", "9"},     {"key 37 1\n", "0"},    {"key 46 1\n", "9"},
        {"key 47 1\n", "f1"},    {"key 58 1\n", "f12"},  {"key 59 1\n", "escape"},
        {"key 63 1\n", "delete"},{"key 64 1\n", "tab"},  {"key 67 1\n", "return"},
        {"key 75 1\n", "space"}, {"key 82 1\n", "left"}, {"key 83 1\n", "right"},
        {"key 84 1\n", "up"},    {"key 85 1\n", "down"}, {"key 91 1\n", "return"},
        {"key 115 1\n", "shift"},{"key 116 1\n", "shift"},{"key 117 1\n", "ctrl"},
        {"key 118 1\n", "ctrl"}, {"key 126 1\n", "caps_lock"},
        {"key 60 1\n", "`"},     {"key 61 1\n", "-"},    {"key 62 1\n", "="},
        {"key 65 1\n", "["},     {"key 66 1\n", "]"},    {"key 68 1\n", ";"},
        {"key 69 1\n", "'"},     {"key 70 1\n", "\\"},   {"key 72 1\n", ","},
        {"key 73 1\n", "."},     {"key 74 1\n", "/"}};
    for (size_t i = 0; i < sizeof codes / sizeof codes[0]; i++)
    {
        CHECK(EXACT(&p, codes[i].cmd, "ok\n"));
        CHECK(strcmp(last_key, codes[i].name) == 0);
    }
    CHECK(PREFIX(&p, "key 200 1\n", "err 2 unknown key"));
    CHECK(PREFIX(&p, "key 0 1\n", "err 2 unknown key"));
    CHECK(PREFIX(&p, "key a 2\n", "err 2 key CODE|NAME"));
    CHECK(PREFIX(&p, "key a\n", "err 2"));
    CHECK(PREFIX(&p, "key averyveryverylongkeynamethatdoesnotfit 1\n", "err 2 bad key"));
    CHECK(PREFIX(&p, "key bogus 1\n", "err 2"));
}

static void test_joy_rtc_watch_shot(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(EXACT(&p, "joy 2 -32768 32767 3\n", "ok\n"));
    CHECK(joy_port == 1 && joy_release == 0 && joy_seen.x == -32768 &&
          joy_seen.y == 32767 && joy_seen.buttons == 3);
    CHECK(EXACT(&p, "joy 1 off\n", "ok\n"));
    CHECK(joy_port == 0 && joy_release == 1);
    CHECK(PREFIX(&p, "joy 3 0 0 0\n", "err 2 joy PORT"));
    CHECK(PREFIX(&p, "joy 0 0 0 0\n", "err 2"));
    CHECK(PREFIX(&p, "joy 1 32768 0 0\n", "err 2"));
    CHECK(PREFIX(&p, "joy 1 -32769 0 0\n", "err 2"));
    CHECK(PREFIX(&p, "joy 1 0 0 4\n", "err 2"));
    CHECK(PREFIX(&p, "joy 1 0 0\n", "err 2"));
    CHECK(PREFIX(&p, "joy x off\n", "err 2"));

    CHECK(EXACT(&p, "rtc\n", "ok date=2024-02-29 time=13:05:09\n"));
    CHECK(EXACT(&p, "rtc set 2031-12-31 23:59:58\n", "ok\n"));
    CHECK(rtc_set_to[0] == 2031 && rtc_set_to[1] == 12 && rtc_set_to[2] == 31 &&
          rtc_set_to[3] == 23 && rtc_set_to[4] == 59 && rtc_set_to[5] == 58);
    CHECK(PREFIX(&p, "rtc set 2031-12 23:59:58\n", "err 2 rtc set"));
    CHECK(PREFIX(&p, "rtc set 2031/12/31 23:59:58\n", "err 2"));
    CHECK(PREFIX(&p, "rtc set 2031-12-31 23:59\n", "err 2"));
    CHECK(PREFIX(&p, "rtc set 20311-12-31 23:59:58\n", "err 2"));
    CHECK(PREFIX(&p, "rtc set 2031-12-31 23:59:58x\n", "err 2"));
    CHECK(PREFIX(&p, "rtc now\n", "err 2 rtc"));
    rtc_fail = CTL_E_UNSUPPORTED;
    CHECK(PREFIX(&p, "rtc\n", "err 13 no clock"));
    CHECK(PREFIX(&p, "rtc set 2031-12-31 23:59:58\n", "err 13 no clock or date"));
    rtc_fail = 0;

    CHECK(EXACT(&p, "watch 70\n", "ok\n"));
    CHECK(watch_addr == 0x70 && watch_len == 1 && watch_rom == 0);
    CHECK(EXACT(&p, "watch 8000 16 rom\n", "ok\n"));
    CHECK(watch_addr == 0x8000 && watch_len == 16 && watch_rom == 1);
    CHECK(EXACT(&p, "watch 8000 rom\n", "ok\n"));
    CHECK(watch_len == 1 && watch_rom == 1);
    CHECK(PREFIX(&p, "watch FFFF 2\n", "err 2 bad length"));
    CHECK(PREFIX(&p, "watch 70 0\n", "err 2 bad length"));
    CHECK(PREFIX(&p, "watch 70 x\n", "err 2 bad length"));
    CHECK(PREFIX(&p, "watch 10000\n", "err 2 watch ADDR"));
    CHECK(PREFIX(&p, "watch 70 1 2 3\n", "err 2 watch ADDR"));
    CHECK(PREFIX(&p, "watch\n", "err 2 watch ADDR"));
    CHECK(EXACT(&p, "watched\n", "12 0070:C000:AB 0071:C002:01\n"));

    CHECK(EXACT(&p, "shot screen.png\n", "ok\n"));
    CHECK(strcmp(shot_name, "screen.png") == 0);
    CHECK(PREFIX(&p, "shot\n", "err 2 shot FILE"));
}

static void test_hw(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    hw_n = 3;
    CHECK(EXACT(&p, "hw\n", "data 32\nvia.ifr=80\nvia.ifr=81\nvia.ifr=82\n"));
    CHECK(hw_group == NULL);
    CHECK(strstr(ctl_talk(&p, "hw all\n"), "ifr=82") != NULL && hw_group == NULL);
    CHECK(strstr(ctl_talk(&p, "hw crtc\n"), "crtc.ifr=80") != NULL);
    CHECK(hw_group != NULL && strcmp(hw_group, "crtc") == 0);
    CHECK(strstr(ctl_talk(&p, "hw ULA\n"), ".ifr=80\n") != NULL);
    CHECK(PREFIX(&p, "hw sound\n", "err 2 hw [via"));
    CHECK(PREFIX(&p, "hw via crtc\n", "err 2"));
    hw_n = 0;
    CHECK(EXACT(&p, "hw\n", "data 0\n\n"));
    hw_n = -CTL_E_BUSY;
    CHECK(PREFIX(&p, "hw\n", "err 6"));
    hw_n = 3;
}

static unsigned log_lines_asked;
static int crash_cleared;
static int crash_present = 1;

static int l_tail(void *user, unsigned lines, char *out, size_t cap)
{
    (void)user;
    log_lines_asked = lines;
    snprintf(out, cap, "one\ntwo\n");
    return 8;
}

static int l_crash(void *user, char *out, size_t cap, int clear)
{
    (void)user;
    if (!crash_present)
    {
        return 0;
    }
    crash_cleared = clear;
    snprintf(out, cap, "crash record 1\ncause: boom\n");
    return 27;
}

static const ctl_log_ops_t log_ops = {l_tail, l_crash};

static void test_log(void)
{
    ctl_proto_t p;
    ctl_ops_t with = ops;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(PREFIX(&p, "log get\n", "err 13"));
    with.log = &log_ops;
    ctl_proto_init(&p, &with, NULL, 0, NULL);
    CHECK(EXACT(&p, "log get\n", "data 7\none\ntwo\n"));
    CHECK(log_lines_asked == 40);
    CHECK(PREFIX(&p, "log get 5\n", "data 7\n") && log_lines_asked == 5);
    CHECK(PREFIX(&p, "log get 0\n", "err 2"));
    CHECK(PREFIX(&p, "log get 201\n", "err 2"));
    CHECK(PREFIX(&p, "log get x\n", "err 2"));
    CHECK(PREFIX(&p, "log last\n", "data 26\ncrash record 1\ncause: boom\n") &&
          crash_cleared == 0);
    CHECK(PREFIX(&p, "log last clear\n", "data 26\n") && crash_cleared == 1);
    CHECK(PREFIX(&p, "log last now\n", "err 2"));
    crash_present = 0;
    CHECK(PREFIX(&p, "log last\n", "err 7 no crash record"));
    CHECK(PREFIX(&p, "log\n", "err 2 log get"));
}

int main(void)
{
    test_status_regs_health();
    test_peek_poke();
    test_find();
    test_keys();
    test_joy_rtc_watch_shot();
    test_hw();
    test_log();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("ctl machine tests passed\n");
    return 0;
}

#include "ctl_proto.h"

#include "ctl_auth.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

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

static int is_paused;

static uint32_t field_count;

static void info(void *user, ctl_info_t *out)
{
    (void)user;
    out->fields = field_count;
    out->machine = "modelb";
    out->fw = "v1";
    out->build = "b1";
    out->caps = "debug,files";
    out->paused = is_paused;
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

static int m_health(void *user, ctl_health_t *h)
{
    (void)user;
    h->fields = 250;
    h->busiest_us = 12345;
    h->late_us = 250;
    h->resyncs = 1;
    h->underruns = 2;
    h->clock_mhz = 1800;
    h->temp_c = 51;
    h->throttled = 0x50000;
    h->free_kb = 9000;
    h->uptime_s = 77;
    h->window = 9;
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

static unsigned rtc_time[6] = {2000, 1, 1, 0, 0, 0};
static const char *rtc_source = "default";

static const char *m_clock_source(void *user)
{
    (void)user;
    return rtc_source;
}

static int m_rtc_get(void *user, unsigned f[6])
{
    (void)user;
    memcpy(f, rtc_time, sizeof rtc_time);
    return 0;
}

static int m_rtc_set(void *user, const unsigned f[6])
{
    (void)user;
    if (f[0] < 2000u || f[0] > 2099u)
    {
        return CTL_E_UNSUPPORTED;
    }
    memcpy(rtc_time, f, sizeof rtc_time);
    rtc_source = "hand";
    return 0;
}

static int joy_port = -1, joy_release;
static joy_stick_t joy_stick;

static int m_joy(void *user, int port, int release, const joy_stick_t *stick)
{
    (void)user;
    joy_port = port;
    joy_release = release;
    joy_stick = *stick;
    return 0;
}

static int mouse_dx, mouse_dy, mouse_btn = -1, mouse_down, mouse_fitted = 1;

static int m_mouse_move(void *user, int dx, int dy)
{
    (void)user;
    mouse_dx += dx;
    mouse_dy += dy;
    return mouse_fitted ? 0 : CTL_E_UNSUPPORTED;
}

static int m_mouse_button(void *user, int button, int down)
{
    (void)user;
    mouse_btn = button;
    mouse_down = down;
    return mouse_fitted ? 0 : CTL_E_UNSUPPORTED;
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

static ctl_run_t run_how;
static uint32_t run_count;
static int pause_calls;
static uint32_t clock_ms;
static acorn_debug_t dbg;

static int m_pause(void *user)
{
    (void)user;
    pause_calls++;
    return 0;
}

static int m_run(void *user, ctl_run_t how, uint32_t count)
{
    (void)user;
    run_how = how;
    run_count = count;
    is_paused = 0;
    return 0;
}

static int m_stop_info(void *user, acorn_stop_t *stop, ctl_regs_t *regs)
{
    (void)user;
    memset(stop, 0, sizeof *stop);
    stop->reason = ACORN_STOP_BP;
    stop->id = 3;
    stop->pc = 0x0E23;
    return m_regs(NULL, regs);
}

static acorn_debug_t *m_debug(void *user)
{
    (void)user;
    return &dbg;
}

static uint32_t m_now(void *user)
{
    (void)user;
    return clock_ms;
}

static int last_reg = -1;
static uint16_t last_reg_value;

static int m_set_reg(void *user, int reg, uint16_t value)
{
    (void)user;
    last_reg = reg;
    last_reg_value = value;
    return 0;
}

static ctl_reset_t last_reset = (ctl_reset_t)-1;
static int reset_err;

static int m_reset(void *user, ctl_reset_t kind)
{
    (void)user;
    last_reset = kind;
    return reset_err;
}

static char disc_call[96];
static int disc_err;

static int m_disc_insert(void *user, int drive, const char *path, int protect,
                         char *why, size_t cap)
{
    (void)user;
    snprintf(disc_call, sizeof disc_call, "insert %d %s %d", drive, path,
             protect);
    if (disc_err != 0)
    {
        snprintf(why, cap, "no luck");
    }
    return disc_err;
}

static int m_disc_eject(void *user, int drive, char *why, size_t cap)
{
    (void)user;
    (void)why;
    (void)cap;
    snprintf(disc_call, sizeof disc_call, "eject %d", drive);
    return disc_err;
}

static int m_disc_protect(void *user, int drive, int on, char *why, size_t cap)
{
    (void)user;
    (void)why;
    (void)cap;
    snprintf(disc_call, sizeof disc_call, "protect %d %d", drive, on);
    return disc_err;
}

static int boot_err;

static int m_boot(void *user, char *why, size_t cap)
{
    (void)user;
    snprintf(disc_call + strlen(disc_call), sizeof disc_call - strlen(disc_call),
             " boot");
    if (boot_err != 0)
    {
        snprintf(why, cap, "no boot option");
    }
    return boot_err;
}

static int m_tape(void *user, ctl_tape_t what, const char *path, char *why,
                  size_t cap)
{
    (void)user;
    (void)why;
    (void)cap;
    snprintf(disc_call, sizeof disc_call, "tape %d %s", (int)what, path);
    return disc_err;
}

static int m_describe(void *user, ctl_describe_emit_t emit, void *ctx)
{
    (void)user;
    emit(ctx, "machine", "modelb");
    emit(ctx, "disc0", "my discs/a.ssd");
    return 0;
}

static char speed_call[32];
static int speed_err;

static int m_speed_get(void *user, ctl_speed_info_t *out)
{
    (void)user;
    out->overclock = 4u;
    out->fastfwd = 3u;
    out->pct = 400u;
    return 0;
}

static int m_speed_set(void *user, ctl_speed_t what, int value, char *why,
                       size_t cap)
{
    (void)user;
    snprintf(speed_call, sizeof speed_call, "speed %d %d", (int)what, value);
    if (speed_err != 0) {
        snprintf(why, cap, "board cannot hold 8x");
    }
    return speed_err;
}

static int m_media_health(void *user, ctl_describe_emit_t emit, void *ctx)
{
    (void)user;
    emit(ctx, "core_idle", "0,99,98,97");
    emit(ctx, "temp_history", "70,71");
    return 0;
}

static int problem_count = 2;

static int m_problems(void *user, ctl_problem_emit_t emit, void *ctx)
{
    (void)user;
    for (int i = 0; i < problem_count - 2; i++) {
        emit(ctx, "warn\tconfig\tini_key_unknown\tconfig/acorn.ini\t7\tSetting not known: a long line that fills the reply buffer quickly, with filler text to pad it");
    }
    if (problem_count > 0) {
        emit(ctx, "error\tbuild\trom_system_missing\troms/OS12.ROM\t0\tSystem ROM not found");
    }
    if (problem_count > 1) {
        emit(ctx, "warn\tconfig\tini_key_unknown\tconfig/acorn.ini\t7\tSetting not known: bogus = 1");
    }
    return 0;
}

static const ctl_media_ops_t media_ops = {.reset = m_reset,
                                          .speed_get = m_speed_get,
                                          .speed_set = m_speed_set,
                                          .health = m_media_health,
                                          .problems = m_problems,
                                          .tape = m_tape,
                                          .describe = m_describe,
                                          .disc_insert = m_disc_insert,
                                          .disc_eject = m_disc_eject,
                                          .disc_protect = m_disc_protect,
                                          .boot = m_boot};

static const ctl_ops_t ops = {.media = &media_ops,
                              .info = info,
                              .set_reg = m_set_reg,
                              .pause = m_pause,
                              .run = m_run,
                              .stop_info = m_stop_info,
                              .debug = m_debug,
                              .now_ms = m_now,
                              .regs = m_regs,
                              .health = m_health,
                              .peek = m_peek,
                              .poke = m_poke,
                              .key = m_key,
                              .joy = m_joy,
                              .mouse_move = m_mouse_move,
                              .mouse_button = m_mouse_button,
                              .rtc_get = m_rtc_get,
                              .rtc_set = m_rtc_set,
                              .clock_source = m_clock_source,
                              .watch_set = m_watch_set,
                              .watched = m_watched,
                              .shot = m_shot};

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
    /* The output ring hands back a wrapped reply in two pieces. */
    {
        size_t total = 0;

        while ((out = ctl_proto_pending(p, &n)), n > 0) {
            memcpy(reply + total, out, n);
            total += n;
            ctl_proto_sent(p, n);
        }
        reply[total] = '\0';
    }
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
    {
        char q[] = "put \"a b\"c d\"e\"";
        char *w[4];

        CHECK(ctl_tokenize(q, w, 4) == 3 && strcmp(w[1], "a bc") == 0 &&
              strcmp(w[2], "d\"e\"") == 0);
    }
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

static int screen_held;
static int screen_ended;

static int s_begin(void *user, ctl_screen_t which, unsigned slot, unsigned *w,
                   unsigned *h)
{
    (void)user;
    (void)slot;
    if (which == CTL_SCREEN_DISPLAY)
        return CTL_E_UNSUPPORTED;
    if (screen_held != 0)
        return CTL_E_BUSY;
    screen_held = 1;
    *w = 4;
    *h = 3;
    return 0;
}

static void s_row(void *user, unsigned slot, unsigned y, uint8_t *rgb)
{
    (void)user;
    (void)slot;
    for (unsigned x = 0; x < 4; x++)
    {
        rgb[3 * x] = (uint8_t)(y * 16 + x);
        rgb[3 * x + 1] = 1;
        rgb[3 * x + 2] = 2;
    }
}

static void s_end(void *user, unsigned slot)
{
    (void)user;
    (void)slot;
    screen_held = 0;
    screen_ended++;
}

static const ctl_screen_ops_t screen_ops = {s_begin, s_row, s_end, NULL};

/* Everything the pump writes until the capture is done. */
static size_t drain_capture(ctl_proto_t *p, uint8_t *out, size_t cap)
{
    size_t total = 0;
    size_t n;

    for (int pass = 0; pass < 100 && p->xfer.kind != CTL_XFER_NONE; pass++)
    {
        const uint8_t *data;

        ctl_proto_pump(p);
        data = ctl_proto_pending(p, &n);
        if (total + n <= cap)
            memcpy(out + total, data, n);
        total += n;
        ctl_proto_sent(p, n);
    }
    return total;
}

static void test_screen(void)
{
    ctl_ops_t sops = ops;
    ctl_proto_t p;
    ctl_proto_t q;
    uint8_t img[512];
    size_t n;

    sops.screen = &screen_ops;
    ctl_proto_init(&p, &sops, NULL, 0, NULL);
    ctl_proto_init(&q, &sops, NULL, 0, NULL);
    CHECK(strncmp(talk(&p, "screen\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "screen shot bmp\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "screen shot display\n"), "err 13", 6) == 0);
    CHECK(strcmp(talk(&p, "screen shot\n"), "data 47 w=4 h=3 fmt=ppm\n") == 0);
    CHECK(strncmp(talk(&q, "screen shot\n"), "err 6", 5) == 0);
    n = drain_capture(&p, img, sizeof img);
    CHECK(n == 47 + 1);
    CHECK(memcmp(img, "P6\n4 3\n255\n", 11) == 0);
    CHECK(img[11 + 3 * 4 * 2] == 32 && img[11 + 1] == 1 && img[11 + 2] == 2);
    CHECK(img[n - 1] == '\n');
    CHECK(screen_held == 0 && screen_ended == 1);

    /* A capture dropped with its client frees the hold. */
    CHECK(strncmp(talk(&p, "screen shot frame png\n"), "data ", 5) == 0);
    CHECK(screen_held == 1);
    ctl_files_abort(&p);
    CHECK(screen_held == 0 && p.xfer.kind == CTL_XFER_NONE);

    sops.screen = NULL;
    CHECK(strncmp(talk(&p, "screen shot\n"), "err 13", 6) == 0);
}

static char shown[64] = "READY\n>";
static int keys_left;

static int m_screen_text(void *user, char *out, size_t cap)
{
    (void)user;
    snprintf(out, cap, "%s", shown);
    return 0;
}

static int m_keys_pending(void *user)
{
    (void)user;
    return keys_left;
}

static void test_conditions(void)
{
    ctl_ops_t cops = ops;
    ctl_proto_t p;
    ctl_hub_t hub;

    cops.screen_text = m_screen_text;
    cops.keys_pending = m_keys_pending;
    memset(&hub, 0, sizeof hub);
    ctl_proto_init(&p, &cops, NULL, 0, NULL);
    ctl_hub_add(&hub, &p);
    clock_ms = 1000;
    is_paused = 0;
    field_count = 100;

    CHECK(strcmp(talk(&p, "wait text READY 500\n"), "ok\n") == 0);
    CHECK(strcmp(talk(&p, "wait text Loading 500\n"), "") == 0 && p.waiting);
    ctl_hub_poll(&hub, 1200);
    CHECK(p.waiting == 1);
    strcpy(shown, "Loading\n");
    ctl_hub_poll(&hub, 1300);
    CHECK(p.waiting == 0 && strcmp(talk(&p, "\n"), "ok\n") == 0);

    CHECK(strcmp(talk(&p, "wait text NEVER 100\n"), "") == 0);
    ctl_hub_poll(&hub, 1500);
    CHECK(strcmp(talk(&p, "\n"), "err 14 timeout\n") == 0);

    CHECK(strcmp(talk(&p, "wait pc E1A2 100\n"), "ok\n") == 0);
    CHECK(strcmp(talk(&p, "wait pc 1234 100\n"), "") == 0);
    ctl_hub_poll(&hub, 1700);
    CHECK(strcmp(talk(&p, "\n"), "err 14 timeout\n") == 0);

    CHECK(strcmp(talk(&p, "wait fields 5\n"), "") == 0);
    field_count = 104;
    ctl_hub_poll(&hub, 1710);
    CHECK(p.waiting == 1);
    field_count = 105;
    ctl_hub_poll(&hub, 1720);
    CHECK(strcmp(talk(&p, "\n"), "ok\n") == 0);

    keys_left = 3;
    CHECK(strcmp(talk(&p, "wait idle 1000\n"), "") == 0);
    keys_left = 0;
    ctl_hub_poll(&hub, 1730);
    CHECK(strcmp(talk(&p, "\n"), "ok\n") == 0);

    /* A stop does not end a condition wait. */
    keys_left = 1;
    CHECK(strcmp(talk(&p, "wait idle 1000\n"), "") == 0);
    {
        acorn_stop_t stop = {ACORN_STOP_BP, 1, 0x0E23, 0, 0, 0};
        ctl_regs_t regs;

        m_regs(NULL, &regs);
        ctl_hub_stopped(&hub, &stop, &regs);
    }
    CHECK(p.waiting == 1);
    keys_left = 0;
    ctl_hub_poll(&hub, 1740);
    CHECK(strcmp(talk(&p, "\n"), "ok\n") == 0);

    CHECK(strncmp(talk(&p, "wait text\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "wait pc ZZ 10\n"), "err 3", 5) == 0);
    CHECK(strncmp(talk(&p, "wait fields x\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "wait idle 99999999\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "wait text \"\" 10\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "wait text aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa 10\n"),
                  "err", 3) == 0);
    cops.screen_text = NULL;
    CHECK(strncmp(talk(&p, "wait idle\n"), "err 13", 6) == 0);
}

static int menu_is_open;
static char menu_keys[64];

static int t_menu_state(void *user, ctl_menu_info_t *info, int first, int max,
                        ctl_menu_row_fn emit, void *ctx)
{
    (void)user;
    info->open = menu_is_open;
    if (!menu_is_open)
    {
        return 0;
    }
    info->cursor = 1;
    info->rows = 2;
    info->first = first < 0 ? 0 : first;
    snprintf(info->title, sizeof info->title, "main menu");
    if (max > 0)
    {
        emit(ctx, 0, "m", "Machine", "BBC\tModel B");
        emit(ctx, 1, "st", "Sound", "On");
    }
    return 0;
}

static int t_menu_open(void *user)
{
    (void)user;
    menu_is_open = 1;
    return 0;
}

static int t_menu_close(void *user)
{
    (void)user;
    menu_is_open = 0;
    return 0;
}

static int t_menu_key(void *user, const char *name)
{
    (void)user;
    if (!menu_is_open)
    {
        return CTL_E_REFUSED;
    }
    if (strcmp(name, "bad") == 0)
    {
        return CTL_E_ARG;
    }
    strncat(menu_keys, name, sizeof menu_keys - strlen(menu_keys) - 2);
    strcat(menu_keys, ",");
    return 0;
}

static const ctl_menu_ops_t menu_ops = {t_menu_state, t_menu_open,
                                        t_menu_close, t_menu_key};

static void test_menu(void)
{
    ctl_ops_t mops = ops;
    ctl_proto_t p;

    ctl_proto_init(&p, &mops, NULL, 0, NULL);
    CHECK(strncmp(talk(&p, "menu state\n"), "err 13", 6) == 0);
    mops.menu = &menu_ops;
    CHECK(strcmp(talk(&p, "menu state\n"), "data 0 open=0\n\n") == 0);
    CHECK(strncmp(talk(&p, "menu key up\n"), "err 10", 6) == 0);
    CHECK(strcmp(talk(&p, "menu open\n"), "ok\n") == 0 && menu_is_open);
    CHECK(strcmp(talk(&p, "menu state\n"),
                 "data 48 open=1 cursor=1 rows=2 first=0 shown=2\n"
                 "main menu\n0\tm\tMachine\tBBC Model B\n1\tst\tSound\tOn\n\n") == 0);
    CHECK(strcmp(talk(&p, "menu key down enter x\n"), "ok\n") == 0);
    CHECK(strcmp(menu_keys, "down,enter,x,") == 0);
    CHECK(strncmp(talk(&p, "menu key bad\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "menu key\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "menu key a b c d e f g h i\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "menu\n"), "err 2", 5) == 0);
    CHECK(strcmp(talk(&p, "menu close\n"), "ok\n") == 0 && !menu_is_open);
}

static void test_session(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(strcmp(talk(&p, "health\n"),
                 "ok fields=250 busiest_ms=12.34 late_ms=0.25 resyncs=1 "
                 "underruns=2 clock_mhz=1800 temp_c=51 throttled=0x50000 "
                 "free_kb=9000 uptime_s=77 window=9 changed_fields=0 pages=0 "
                 "sync=timer swaps=0 shown_twice=0 dropped=0 "
                 "vsync_period_us=0 swap_latency_max_us=0 build=b1 "
                 "core_idle=0,99,98,97 temp_history=70,71\n") == 0);
    CHECK(strncmp(talk(&p, "health now\n"), "err 2", 5) == 0);
    CHECK(strcmp(talk(&p, "hello\n"),
                 "ok name=acorn-pi proto=1 fw=v1 build=b1 machine=modelb cpu=6502 "
                 "auth=open caps=debug,files firmware=0\n") == 0);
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

static void test_auth(void)
{
    ctl_proto_t p;
    ctl_authfail_t t;
    unsigned char mac[32];
    char hex[65];
    char cmd[100];
    const char *nonce = "00112233445566778899aabbccddeeff";

    /* RFC 4231 test case 2. */
    ctl_hmac_sha256("Jefe", 4, "what do ya want for nothing?", 28, mac);
    CHECK(mac[0] == 0x5b && mac[1] == 0xdc && mac[2] == 0xc1 && mac[31] == 0x43);
    /* A key longer than a block is hashed first (RFC 4231 test case 6). */
    {
        unsigned char key[131];

        memset(key, 0xaa, sizeof key);
        ctl_hmac_sha256(key, sizeof key,
                        "Test Using Larger Than Block-Size Key - Hash Key First",
                        54, mac);
        CHECK(mac[0] == 0x60 && mac[1] == 0xe4 && mac[2] == 0x31 && mac[31] == 0x54);
    }
    CHECK(ctl_password_valid("12345678"));
    CHECK(!ctl_password_valid("1234567"));
    CHECK(!ctl_password_valid(NULL));

    ctl_auth_response("hunter22", nonce, hex);
    CHECK(ctl_auth_verify("hunter22", nonce, hex));
    CHECK(!ctl_auth_verify("hunter23", nonce, hex));
    CHECK(!ctl_auth_verify("hunter22", nonce, "abc"));

    ctl_proto_init(&p, &ops, NULL, 1, nonce);
    ctl_proto_set_password(&p, "hunter22");
    CHECK(strcmp(talk(&p, "auth 00\n"), "err 11 login failed\n") == 0);
    CHECK(strcmp(talk(&p, "regs\n"), "err 11 auth required\n") == 0);
    snprintf(cmd, sizeof cmd, "auth %s\n", hex);
    CHECK(strcmp(talk(&p, cmd), "ok\n") == 0);
    CHECK(strcmp(talk(&p, "events on\n"), "ok\n") == 0);

    /* Five failures close the connection. */
    ctl_proto_init(&p, &ops, NULL, 1, nonce);
    ctl_proto_set_password(&p, "hunter22");
    for (int i = 0; i < CTL_AUTH_FAIL_LIMIT; i++)
    {
        CHECK(!ctl_proto_done(&p));
        talk(&p, "auth bad\n");
    }
    CHECK(ctl_proto_done(&p));

    memset(&t, 0, sizeof t);
    for (int i = 0; i < CTL_AUTH_FAIL_LIMIT - 1; i++)
    {
        ctl_authfail_record(&t, 7, 1000);
    }
    CHECK(!ctl_authfail_blocked(&t, 7, 1000));
    ctl_authfail_record(&t, 7, 1000);
    CHECK(ctl_authfail_blocked(&t, 7, 1000 + CTL_AUTH_BLOCK_MS - 1));
    CHECK(!ctl_authfail_blocked(&t, 8, 1000));
    CHECK(!ctl_authfail_blocked(&t, 7, 1000 + CTL_AUTH_BLOCK_MS));
    /* More addresses than slots still records the newest. */
    for (uint32_t a = 100; a < 120; a++)
    {
        for (int i = 0; i < CTL_AUTH_FAIL_LIMIT; i++)
        {
            ctl_authfail_record(&t, a, 2000);
        }
    }
    CHECK(ctl_authfail_blocked(&t, 119, 2001));
    ctl_authfail_clear(&t, 119);
    CHECK(!ctl_authfail_blocked(&t, 119, 2001));

    /* Failures from many addresses never push a blocked one out. */
    memset(&t, 0, sizeof t);
    for (int i = 0; i < CTL_AUTH_FAIL_LIMIT; i++)
        ctl_authfail_record(&t, 1, 5000);
    for (uint32_t a = 10; a < 40; a++)
        ctl_authfail_record(&t, a, 5001 + a);
    CHECK(ctl_authfail_blocked(&t, 1, 6000));
    /* A few failures are forgotten after a block's time. */
    ctl_authfail_record(&t, 2, 7000);
    ctl_authfail_record(&t, 2, 7000);
    for (int i = 0; i < CTL_AUTH_FAIL_LIMIT - 2; i++)
        ctl_authfail_record(&t, 2, 7000 + CTL_AUTH_BLOCK_MS + 1);
    CHECK(!ctl_authfail_blocked(&t, 2, 7000 + CTL_AUTH_BLOCK_MS + 1));
    /* Each further run of failures doubles the block, up to an hour. */
    memset(&t, 0, sizeof t);
    {
        uint32_t now = 100000;
        uint32_t block = CTL_AUTH_BLOCK_MS;

        for (int round = 0; round < 9; round++)
        {
            uint32_t want = block > CTL_AUTH_BLOCK_MAX_MS ? CTL_AUTH_BLOCK_MAX_MS : block;

            for (int i = 0; i < CTL_AUTH_FAIL_LIMIT; i++)
                ctl_authfail_record(&t, 5, now);
            CHECK(ctl_authfail_blocked(&t, 5, now + want - 1));
            CHECK(!ctl_authfail_blocked(&t, 5, now + want));
            now += want;
            block *= 2;
        }
    }
}

static void test_crc(void)
{
    CHECK(ctl_crc32_update(0, "123456789", 9) == 0xCBF43926u);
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
    CHECK(strcmp(talk(&p, "joy 2 -32768 32767 3\n"), "ok\n") == 0);
    CHECK(joy_port == 1 && !joy_release && joy_stick.x == -32768 &&
          joy_stick.y == 32767 && joy_stick.buttons == 3);
    CHECK(strcmp(talk(&p, "joy 1 off\n"), "ok\n") == 0 && joy_port == 0 &&
          joy_release && joy_stick.x == 0);
    CHECK(strncmp(talk(&p, "joy 3 0 0 0\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "joy 1 32768 0 0\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "joy 1 0 0 4\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "joy 1 0 0\n"), "err 2", 5) == 0);
    CHECK(strcmp(talk(&p, "mouse move 5 -3\n"), "ok\n") == 0 &&
          mouse_dx == 5 && mouse_dy == -3);
    CHECK(strcmp(talk(&p, "mouse button 3 down\n"), "ok\n") == 0 &&
          mouse_btn == 3 && mouse_down == 1);
    CHECK(strcmp(talk(&p, "mouse button 1 up\n"), "ok\n") == 0 &&
          mouse_btn == 1 && mouse_down == 0);
    CHECK(strncmp(talk(&p, "mouse button 4 down\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "mouse button 1 hold\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "mouse move 5\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "mouse move 40000 0\n"), "err 2", 5) == 0);
    mouse_fitted = 0;
    CHECK(strncmp(talk(&p, "mouse move 1 1\n"), "err 13", 6) == 0);
    mouse_fitted = 1;
    CHECK(strcmp(talk(&p, "rtc\n"),
                 "ok date=2000-01-01 time=00:00:00 source=default\n") == 0);
    CHECK(strcmp(talk(&p, "rtc set 2024-12-31 23:59:58\n"), "ok\n") == 0);
    CHECK(strcmp(talk(&p, "rtc\n"),
                 "ok date=2024-12-31 time=23:59:58 source=hand\n") == 0);
    rtc_source = "network";
    CHECK(strstr(talk(&p, "rtc\n"), " source=network\n") != NULL);
    rtc_source = "hand";
    CHECK(rtc_time[0] == 2024 && rtc_time[1] == 12 && rtc_time[2] == 31 &&
          rtc_time[3] == 23 && rtc_time[4] == 59 && rtc_time[5] == 58);
    CHECK(strncmp(talk(&p, "rtc set 1999-01-01 00:00:00\n"), "err 13", 6) == 0);
    CHECK(strncmp(talk(&p, "rtc set 2024-12 23:59:58\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "rtc set 2024-12-31 23:59\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "rtc now\n"), "err 2", 5) == 0);
    CHECK(strcmp(talk(&p, "shot /shots/a.bmp\n"), "ok\n") == 0);
    CHECK(strcmp(shot_path, "/shots/a.bmp") == 0);
    CHECK(strcmp(talk(&p, "status\n"),
                 "ok model=modelb state=running pc=E1A2 fields=0\n") == 0);
}

static void test_run_control(void)
{
    ctl_proto_t a;
    ctl_proto_t b;
    ctl_hub_t hub;
    acorn_stop_t stop = {ACORN_STOP_WATCH, 2, 0x0E23, 0x0070, 0x0E20, 0x55};
    ctl_regs_t regs;

    memset(&hub, 0, sizeof hub);
    acorn_debug_init(&dbg);
    ctl_proto_init(&a, &ops, NULL, 0, NULL);
    ctl_proto_init(&b, &ops, NULL, 0, NULL);
    ctl_hub_add(&hub, &a);
    ctl_hub_add(&hub, &b);
    m_regs(NULL, &regs);
    is_paused = 0;
    CHECK(strcmp(talk(&a, "step\n"), "err 5 not paused\n") == 0);
    CHECK(strcmp(talk(&a, "resume\n"), "err 5 not paused\n") == 0);
    CHECK(strcmp(talk(&a, "pause\n"), "ok\n") == 0 && pause_calls == 1);
    CHECK(strcmp(talk(&a, "events on\n"), "ok\n") == 0);
    /* A stop reaches the client that asked for events, and not the other. */
    is_paused = 1;
    ctl_hub_stopped(&hub, &stop, &regs);
    CHECK(strcmp(talk(&a, "\n"),
                 "! stopped reason=watch pc=0E23 id=2 addr=0070 wpc=0E20 "
                 "val=55 a=0A x=FF y=00 s=F3 p=24\n") == 0);
    CHECK(strcmp(talk(&b, "\n"), "") == 0);
    CHECK(strcmp(talk(&a, "pause\n"), "ok\n") == 0 && pause_calls == 1);
    CHECK(strcmp(talk(&a, "step 5\n"), "ok\n! resumed\n") == 0);
    CHECK(run_how == CTL_RUN_STEP && run_count == 5);
    is_paused = 1;
    CHECK(strcmp(talk(&a, "stepover\n"), "ok\n! resumed\n") == 0 &&
          run_how == CTL_RUN_OVER);
    is_paused = 1;
    CHECK(strcmp(talk(&a, "finish\n"), "ok\n! resumed\n") == 0 &&
          run_how == CTL_RUN_OUT);
    is_paused = 1;
    CHECK(strncmp(talk(&a, "step 0\n"), "err 2", 5) == 0);
    CHECK(strcmp(talk(&a, "run 3000\n"), "ok\n! resumed\n") == 0);
    CHECK(run_how == CTL_RUN_RESUME);
    CHECK(acorn_debug_bp_at(&dbg, 0) != NULL &&
          acorn_debug_bp_at(&dbg, 0)->addr == 0x3000 &&
          acorn_debug_bp_at(&dbg, 0)->temp == 1);
    /* wait: already stopped answers at once; running parks until a stop. */
    is_paused = 1;
    CHECK(strcmp(talk(&b, "wait\n"), "ok state=paused reason=bp pc=0E23 id=3\n") == 0);
    is_paused = 0;
    clock_ms = 1000;
    CHECK(strcmp(talk(&b, "wait 200\n"), "") == 0 && b.waiting);
    ctl_hub_poll(&hub, 1100);
    CHECK(b.waiting == 1);
    ctl_hub_stopped(&hub, &stop, &regs);
    CHECK(b.waiting == 0);
    CHECK(strncmp(talk(&b, "\n"), "ok state=paused reason=watch pc=0E23", 36) == 0);
    is_paused = 0;
    CHECK(strcmp(talk(&b, "wait 100\n"), "") == 0);
    ctl_hub_poll(&hub, 1050);
    CHECK(b.waiting == 1);
    ctl_hub_poll(&hub, 1100);
    CHECK(strcmp(talk(&b, "\n"), "ok state=running\n") == 0);
}

/* A stop or a wait reply is never lost to a full output or split a transfer. */
static void test_owed_events(void)
{
    ctl_proto_t a;
    ctl_hub_t hub;
    acorn_stop_t stop = {ACORN_STOP_BP, 1, 0x0E23, 0, 0, 0};
    ctl_regs_t regs;
    static uint8_t fill[CTL_OUT_SIZE];
    size_t n;
    const uint8_t *out;

    memset(&hub, 0, sizeof hub);
    ctl_proto_init(&a, &ops, NULL, 0, NULL);
    ctl_hub_add(&hub, &a);
    m_regs(NULL, &regs);
    CHECK(strcmp(talk(&a, "events on\n"), "ok\n") == 0);
    a.waiting = 1;
    CHECK(ctl_out_put(&a.out, fill, ctl_out_space(&a.out) - 10) == 0);
    ctl_hub_stopped(&hub, &stop, &regs);
    CHECK(a.owed_n == 2);
    ctl_proto_flush_owed(&a);
    CHECK(a.owed_n == 2);
    ctl_proto_pending(&a, &n);
    ctl_proto_sent(&a, n);
    ctl_proto_flush_owed(&a);
    CHECK(a.owed_n == 0);
    out = ctl_proto_pending(&a, &n);
    CHECK(n > 0 && strncmp((const char *)out, "ok state=paused reason=bp", 25) == 0);
    ctl_proto_sent(&a, n);
    /* During a transfer the lines wait until it ends. */
    a.xfer.kind = CTL_XFER_GET;
    ctl_hub_resumed(&hub);
    CHECK(a.owed_n == 1);
    ctl_proto_pending(&a, &n);
    CHECK(n == 0);
    a.xfer.kind = CTL_XFER_NONE;
    ctl_proto_flush_owed(&a);
    out = ctl_proto_pending(&a, &n);
    CHECK(n == 10 && memcmp(out, "! resumed\n", 10) == 0);
}

static void test_debugger(void)
{
    ctl_proto_t p;
    const char *r;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    acorn_debug_init(&dbg);
    /* eval reads the registers and memory: A is 0A, X FF, S F3. */
    CHECK(strcmp(talk(&p, "eval A + 1\n"), "ok value=B\n") == 0);
    CHECK(strcmp(talk(&p, "eval X == 0FF && S == 0F3\n"), "ok value=1\n") == 0);
    mem[0x70] = 0x42;
    CHECK(strcmp(talk(&p, "eval @70 + 1\n"), "ok value=43\n") == 0);
    CHECK(strncmp(talk(&p, "eval A +\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "eval\n"), "err 2", 5) == 0);
    /* Breakpoints. */
    CHECK(strcmp(talk(&p, "bp add E23\n"), "ok id=1\n") == 0);
    CHECK(strcmp(talk(&p, "bp add C000 if A == 5 && X == 1\n"), "ok id=2\n") == 0);
    CHECK(strcmp(talk(&p, "bp add 8000 bank=3 temp ignore=2\n"), "ok id=3\n") == 0);
    CHECK(strncmp(talk(&p, "bp add zz\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "bp add 1000 if A ==\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "bp add 1000 bank=16\n"), "err 2", 5) == 0);
    r = talk(&p, "bp list\n");
    CHECK(strstr(r, "data ") == r);
    CHECK(strstr(r, "id=1 addr=0E23 hits=0 on=1\n") != NULL);
    CHECK(strstr(r, "id=2 addr=C000 cond=A == 5 && X == 1 hits=0 on=1\n") != NULL);
    CHECK(strstr(r, "id=3 addr=8000 bank=3 hits=0 on=1") != NULL);
    CHECK(strcmp(talk(&p, "bp disable 1\n"), "ok\n") == 0);
    CHECK(strstr(talk(&p, "bp list\n"), "id=1 addr=0E23 hits=0 on=0") != NULL);
    CHECK(strcmp(talk(&p, "bp enable 1\n"), "ok\n") == 0);
    CHECK(strcmp(talk(&p, "bp del 2\n"), "ok\n") == 0);
    CHECK(strncmp(talk(&p, "bp del 2\n"), "err 7", 5) == 0);
    CHECK(strcmp(talk(&p, "bp del all\n"), "ok\n") == 0);
    CHECK(strcmp(talk(&p, "bp list\n"), "data 0\n\n") == 0);
    /* Watches: the extended forms keep several, the Elkulator form logs. */
    CHECK(strcmp(talk(&p, "watch add 70 2 rw\n"), "ok id=4\n") == 0);
    CHECK(strcmp(talk(&p, "watch add 2000 w rom bank=3\n"), "ok id=5\n") == 0);
    CHECK(strncmp(talk(&p, "watch add 70\n"), "err 2", 5) == 0);
    r = talk(&p, "watch list\n");
    CHECK(strstr(r, "id=4 addr=0070 len=2 kind=rw hits=0 on=1") != NULL);
    CHECK(strstr(r, "id=5 addr=2000 len=1 kind=w rom=1 hits=0 on=1") != NULL);
    CHECK(strcmp(talk(&p, "watch del 4\n"), "ok\n") == 0);
    CHECK(strcmp(talk(&p, "watch clear\n"), "ok\n") == 0);
    CHECK(strcmp(talk(&p, "watch list\n"), "data 0\n\n") == 0);
    /* A full list of long conditions stays inside the reply buffer. */
    for (int width = 150; width < 186; width += 3)
    {
        char cmd[256];

        snprintf(cmd, sizeof cmd, "bp add 1000 if A == %0*d\n", width, 5);
        for (int i = 0; i < 20; i++)
        {
            CHECK(strncmp(talk(&p, cmd), "ok id=", 6) == 0);
        }
        r = talk(&p, "bp list\n");
        CHECK(strstr(r, "data ") == r);
        CHECK(atoi(r + 5) > 0 && atoi(r + 5) <= 3072);
        CHECK(strcmp(talk(&p, "bp del all\n"), "ok\n") == 0);
    }
    /* Registers: only while stopped. */
    is_paused = 0;
    CHECK(strcmp(talk(&p, "reg A 12\n"), "err 5 not paused\n") == 0);
    is_paused = 1;
    CHECK(strcmp(talk(&p, "reg a 12\n"), "ok\n") == 0);
    CHECK(last_reg == ACORN_REG_A && last_reg_value == 0x12);
    CHECK(strcmp(talk(&p, "reg PC C100\n"), "ok\n") == 0 && last_reg == ACORN_REG_PC);
    CHECK(strncmp(talk(&p, "reg A 100\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "reg Q 1\n"), "err 2", 5) == 0);
    is_paused = 0;
    /* Disassembly. */
    mem[0xC000] = 0xA9;
    mem[0xC001] = 0x01;
    mem[0xC002] = 0x20;
    mem[0xC003] = 0x10;
    mem[0xC004] = 0xC0;
    {
        const char *lines = "C000\tA9 01\tLDA #&01\nC002\t20 10 C0\tJSR &C010";
        char want[128];

        snprintf(want, sizeof want, "data %zu\n%s\n", strlen(lines), lines);
        CHECK(strcmp(talk(&p, "dis C000 2\n"), want) == 0);
    }
    CHECK(strncmp(talk(&p, "dis C000 65\n"), "err 2", 5) == 0);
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

/* Large peeks pipelined behind a client that does not read: every command is
 * answered, with err 6 when the reply would not fit, never silently dropped. */
static void test_peek_pipelined(void)
{
    ctl_proto_t p;
    const char *cmds = "peek 0 4096\npeek 0 4096\npeek 0 4096\npeek 0 4096\n";
    const size_t total = strlen(cmds);
    size_t used = 0;
    size_t pending;
    int lines = 0;
    int busy = 0;
    int whole = 0;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    for (int round = 0; round < 100 && used < total; round++)
    {
        size_t n = ctl_proto_receive(&p, (const uint8_t *)cmds + used, total - used);

        used += n;
        if (n != 0)
            continue; /* the client reads only when the port stops taking commands */
        const char *out = (const char *)ctl_proto_pending(&p, &pending);

        for (size_t i = 0; i < pending; i++)
            lines += out[i] == '\n';
        busy += pending >= 5 && strstr(out, "err 6") != NULL;
        whole += pending >= 8193;
        ctl_proto_sent(&p, pending);
    }
    {
        const char *out = (const char *)ctl_proto_pending(&p, &pending);

        for (size_t i = 0; i < pending; i++)
            lines += out[i] == '\n';
        busy += strstr(out, "err 6") != NULL;
        whole += pending >= 8193;
    }
    CHECK(used == total);
    CHECK(lines == 4);
    CHECK(whole >= 1 && busy >= 1);
    CHECK(!p.closing);
}

static void test_media(void)
{
    ctl_proto_t p;
    ctl_ops_t bare = ops;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(strcmp(talk(&p, "reset break\n"), "ok\n") == 0);
    CHECK(last_reset == CTL_RESET_BREAK);
    CHECK(strcmp(talk(&p, "RESET Power\n"), "ok\n") == 0);
    CHECK(last_reset == CTL_RESET_POWER);
    CHECK(strcmp(talk(&p, "reset ctrl\n"), "ok\n") == 0);
    CHECK(last_reset == CTL_RESET_CTRL);
    CHECK(strcmp(talk(&p, "reset shift\n"), "ok\n") == 0);
    CHECK(last_reset == CTL_RESET_SHIFT);
    CHECK(strncmp(talk(&p, "reset\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "reset warm\n"), "err 2", 5) == 0);
    reset_err = CTL_E_BUSY;
    CHECK(strncmp(talk(&p, "reset break\n"), "err 6", 5) == 0);
    reset_err = 0;
    CHECK(strcmp(talk(&p, "disc insert 0 discs/a.ssd\n"), "ok\n") == 0);
    CHECK(strcmp(disc_call, "insert 0 discs/a.ssd 0") == 0);
    CHECK(strcmp(talk(&p, "disc insert 1 \"discs/b.dsd\" ro\n"), "ok\n") == 0);
    CHECK(strcmp(disc_call, "insert 1 discs/b.dsd 1") == 0);
    CHECK(strcmp(talk(&p, "disc insert 0 discs/a.ssd boot\n"), "ok\n") == 0);
    CHECK(strcmp(disc_call, "insert 0 discs/a.ssd 0 boot") == 0);
    CHECK(strcmp(talk(&p, "disc insert 0 discs/a.ssd ro boot\n"), "ok\n") == 0);
    CHECK(strcmp(disc_call, "insert 0 discs/a.ssd 1 boot") == 0);
    CHECK(strncmp(talk(&p, "disc insert 0 a.ssd boot ro\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "disc insert 0 a.ssd ro rw boot\n"), "err 2", 5) == 0);
    disc_call[0] = '\0';
    CHECK(strncmp(talk(&p, "disc insert 1 discs/b.dsd boot\n"), "err 2", 5) == 0);
    CHECK(disc_call[0] == '\0');
    CHECK(strcmp(talk(&p, "disc insert 0 boot\n"), "ok\n") == 0);
    CHECK(strcmp(disc_call, "insert 0 boot 0") == 0);
    disc_call[0] = '\0';
    CHECK(strcmp(talk(&p, "boot\n"), "ok\n") == 0);
    CHECK(strcmp(disc_call, " boot") == 0);
    boot_err = CTL_E_REFUSED;
    CHECK(strcmp(talk(&p, "boot\n"), "err 10 no boot option\n") == 0);
    boot_err = 0;
    CHECK(strncmp(talk(&p, "boot now\n"), "err 2", 5) == 0);
    CHECK(strcmp(talk(&p, "disc eject 1\n"), "ok\n") == 0);
    CHECK(strcmp(disc_call, "eject 1") == 0);
    CHECK(strcmp(talk(&p, "disc protect 0 on\n"), "ok\n") == 0);
    CHECK(strcmp(disc_call, "protect 0 1") == 0);
    CHECK(strncmp(talk(&p, "disc protect 0 maybe\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "disc eject 4\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "disc insert 0\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "disc insert 0 ../x.ssd\n"), "err 10", 6) == 0);
    CHECK(strncmp(talk(&p, "disc insert 0 config/acorn.ini\n"), "err 10", 6) == 0);
    CHECK(strcmp(talk(&p, "tape insert t/a.tap\n"), "ok\n") == 0);
    CHECK(strcmp(disc_call, "tape 0 t/a.tap") == 0);
    CHECK(strcmp(talk(&p, "tape eject\n"), "ok\n") == 0);
    CHECK(strcmp(disc_call, "tape 1 ") == 0);
    CHECK(strcmp(talk(&p, "tape rewind\n"), "ok\n") == 0);
    CHECK(strcmp(disc_call, "tape 2 ") == 0);
    CHECK(strncmp(talk(&p, "tape insert\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "tape insert ../x\n"), "err 10", 6) == 0);
    CHECK(strcmp(talk(&p, "machine info\n"),
                 "data 35\nmachine=modelb\ndisc0=my discs/a.ssd\n") == 0);
    CHECK(strncmp(talk(&p, "machine\n"), "err 2", 5) == 0);
    CHECK(strcmp(talk(&p, "speed\n"),
                 "data 37\noverclock=4 fastfwd=unlimited pct=400\n") == 0);
    CHECK(strncmp(talk(&p, "speed overclock 8x\n"), "ok", 2) == 0);
    CHECK(strcmp(speed_call, "speed 0 3") == 0);
    CHECK(strncmp(talk(&p, "speed fastfwd unlimited\n"), "ok", 2) == 0);
    CHECK(strcmp(speed_call, "speed 1 3") == 0);
    CHECK(strncmp(talk(&p, "speed overclock 128x\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "speed overclock 64x\n"), "ok", 2) == 0);
    CHECK(strcmp(speed_call, "speed 0 6") == 0);
    CHECK(strncmp(talk(&p, "speed fastfwd fast\n"), "err 2", 5) == 0);
    CHECK(strncmp(talk(&p, "speed turbo\n"), "err 2", 5) == 0);
    speed_err = CTL_E_REFUSED;
    CHECK(strcmp(talk(&p, "speed overclock 8x\n"),
                 "err 10 board cannot hold 8x\n") == 0);
    speed_err = 0;
    CHECK(strcmp(talk(&p, "problems\n"),
                 "data 143\nerror\tbuild\trom_system_missing\troms/OS12.ROM\t0\t"
                 "System ROM not found\nwarn\tconfig\tini_key_unknown\t"
                 "config/acorn.ini\t7\tSetting not known: bogus = 1\n") == 0);
    problem_count = 40;
    {
        const char *r = talk(&p, "problems\n");

        CHECK(strncmp(r, "data ", 5) == 0);
        CHECK(strstr(r, "\tmore\t\t0\t") != NULL &&
              strstr(r, " more problems not listed") != NULL);
    }
    problem_count = 0;
    CHECK(strcmp(talk(&p, "problems\n"), "ok\n") == 0);
    CHECK(strncmp(talk(&p, "problems x\n"), "err 2", 5) == 0);
    disc_err = CTL_E_UNSUPPORTED;
    CHECK(strcmp(talk(&p, "disc insert 0 a.ssd\n"), "err 13 no luck\n") == 0);
    disc_err = 0;
    bare.media = NULL;
    ctl_proto_init(&p, &bare, NULL, 0, NULL);
    CHECK(strncmp(talk(&p, "reset break\n"), "err 13", 6) == 0);
    CHECK(strncmp(talk(&p, "disc eject 0\n"), "err 13", 6) == 0);
    CHECK(strncmp(talk(&p, "tape rewind\n"), "err 13", 6) == 0);
    CHECK(strncmp(talk(&p, "machine info\n"), "err 13", 6) == 0);
    CHECK(strncmp(talk(&p, "speed\n"), "err 13", 6) == 0);
    CHECK(strncmp(talk(&p, "problems\n"), "err 13", 6) == 0);
}

/* A card that is a flat table of paths, for the boot recovery pass. */
#define MEM_MAX 32
static struct
{
    char path[64];
    int is_dir;
    int used;
} fs[MEM_MAX];

static void fs_add(const char *path, int is_dir)
{
    for (int i = 0; i < MEM_MAX; i++)
    {
        if (!fs[i].used)
        {
            snprintf(fs[i].path, sizeof fs[i].path, "%s", path);
            fs[i].is_dir = is_dir;
            fs[i].used = 1;
            return;
        }
    }
}

static int fs_find(const char *path)
{
    for (int i = 0; i < MEM_MAX; i++)
        if (fs[i].used && strcasecmp(fs[i].path, path) == 0)
            return i;
    return -1;
}

static int fs_list(void *user, const char *dir, ctl_dir_emit_t emit, void *ctx)
{
    size_t n = strlen(dir);

    (void)user;
    for (int i = 0; i < MEM_MAX; i++)
    {
        const char *name = fs[i].path;
        ctl_dirent_t e;

        if (!fs[i].used)
            continue;
        if (n != 0)
        {
            if (strncmp(name, dir, n) != 0 || name[n] != '/')
                continue;
            name += n + 1;
        }
        if (strchr(name, '/') != NULL)
            continue;
        memset(&e, 0, sizeof e);
        snprintf(e.name, sizeof e.name, "%s", name);
        e.is_dir = fs[i].is_dir;
        emit(ctx, &e);
    }
    return 0;
}

static int fs_stat(void *user, const char *path, ctl_dirent_t *out)
{
    int i = fs_find(path);

    (void)user;
    if (i >= 0)
    {
        memset(out, 0, sizeof *out);
        out->is_dir = fs[i].is_dir;
    }
    return i >= 0 ? 0 : -1;
}

static int fs_opened;

static int fs_write_close(void *user, int commit)
{
    (void)user;
    (void)commit;
    return 0;
}

static int fs_write_open(void *user, const char *path, uint64_t size)
{
    (void)user;
    (void)path;
    (void)size;
    fs_opened++;
    return 0;
}

static int fs_remove(void *user, const char *path)
{
    int i = fs_find(path);

    (void)user;
    if (i >= 0)
        fs[i].used = 0;
    return i >= 0 ? 0 : -1;
}

static int fs_rename(void *user, const char *from, const char *to)
{
    int i = fs_find(from);

    (void)user;
    if (i < 0 || fs_find(to) >= 0)
        return -1;
    snprintf(fs[i].path, sizeof fs[i].path, "%s", to);
    return 0;
}

/* The swap's call order: at no point are both the old and the new file
 * absent, and a failed second step puts the old file back. */
static char swap_log[256];
static int swap_fail_on; /* 1-based call that fails, 0 for none */
static int swap_calls;
static int swap_exists; /* the file being replaced is there */

static int swap_step(const char *what, const char *a, const char *b, int missing)
{
    size_t n = strlen(swap_log);

    snprintf(swap_log + n, sizeof swap_log - n, "%s %s %s;", what, a, b);
    swap_calls++;
    if (swap_calls == swap_fail_on)
        return 9;
    return missing ? 4 : 0;
}

static int swap_unlink(void *user, const char *path)
{
    (void)user;
    return swap_step("rm", path, "", 0);
}

static int swap_rename(void *user, const char *from, const char *to)
{
    (void)user;
    return swap_step("mv", from, to, !swap_exists && strcmp(from, "f") == 0);
}

static int run_swap(int exists, int fail_on)
{
    static const ctl_swap_ops_t ops = {swap_unlink, swap_rename, 4};

    swap_log[0] = '\0';
    swap_calls = 0;
    swap_exists = exists;
    swap_fail_on = fail_on;
    return ctl_swap_in(&ops, NULL, "t", "f");
}

static void test_swap(void)
{
    CHECK(run_swap(1, 0) == 0);
    CHECK(strcmp(swap_log, "rm f.putold ;mv f f.putold;mv t f;rm f.putold ;") == 0);
    CHECK(run_swap(0, 0) == 0);
    CHECK(strcmp(swap_log, "rm f.putold ;mv f f.putold;mv t f;") == 0);
    CHECK(run_swap(1, 3) == 9);
    CHECK(strcmp(swap_log, "rm f.putold ;mv f f.putold;mv t f;mv f.putold f;") == 0);
    CHECK(run_swap(1, 2) == 9);
    CHECK(strcmp(swap_log, "rm f.putold ;mv f f.putold;") == 0);
}

static void test_recover(void)
{
    ctl_card_ops_t card;

    memset(&card, 0, sizeof card);
    card.list = fs_list;
    card.stat = fs_stat;
    card.remove = fs_remove;
    card.rename = fs_rename;
    fs_add("config", 1);
    fs_add("config/acorn.ini.putold", 0); /* replace stopped after the old one moved aside */
    fs_add("config/acorn.ini.putnew", 0);
    fs_add("d", 1);
    fs_add("d/a.ssd", 0);                 /* replace stopped before the swap */
    fs_add("d/a.ssd.putnew", 0);
    fs_add("d/b.ssd.putnew", 0);          /* new file, never swapped in */
    fs_add("d/c.ssd", 0);
    fs_add("d/c.ssd.putold", 0);          /* swapped in, old one not yet deleted */
    fs_add("d/c.ssd.putnew2", 0);         /* not ours */
    ctl_recover_old(&card, NULL, NULL);
    CHECK(fs_find("config/acorn.ini") >= 0);
    CHECK(fs_find("config/acorn.ini.putold") < 0);
    CHECK(fs_find("config/acorn.ini.putnew") < 0);
    CHECK(fs_find("d/a.ssd") >= 0 && fs_find("d/a.ssd.putnew") < 0);
    CHECK(fs_find("d/b.ssd") < 0 && fs_find("d/b.ssd.putnew") < 0);
    CHECK(fs_find("d/c.ssd") >= 0 && fs_find("d/c.ssd.putold") < 0);
    CHECK(fs_find("d/c.ssd.putnew2") >= 0);
}

static void test_card_commands(void)
{
    ctl_proto_t p;
    ctl_card_ops_t card;
    ctl_ops_t with_card = ops;

    memset(&card, 0, sizeof card);
    card.list = fs_list;
    card.stat = fs_stat;
    card.remove = fs_remove;
    card.rename = fs_rename;
    card.write_open = fs_write_open;
    card.write_close = fs_write_close;
    with_card.card = &card;
    memset(fs, 0, sizeof fs);
    fs_add("games", 1);
    fs_add("games/sub", 1);
    fs_add("a.txt", 0);
    ctl_proto_init(&p, &with_card, NULL, 0, NULL);
    CHECK(strncmp(talk(&p, "put games 4\n"), "err 10", 6) == 0);
    CHECK(strncmp(talk(&p, "put GAMES 4\n"), "err 10", 6) == 0);
    CHECK(fs_opened == 0);
    CHECK(strncmp(talk(&p, "put a.txt 0\n"), "ok size=0", 9) == 0);
    CHECK(fs_opened == 1);
    CHECK(strncmp(talk(&p, "mv games games/sub/x\n"), "err 10", 6) == 0);
    CHECK(strncmp(talk(&p, "mv Games games/sub\n"), "err 10", 6) == 0);
    CHECK(strcmp(talk(&p, "mv a.txt b.txt\n"), "ok\n") == 0);
    CHECK(strcmp(talk(&p, "mv games gamesold\n"), "ok\n") == 0);
}

static void test_evictable(void)
{
    ctl_proto_t p;
    ctl_ops_t ops;

    memset(&ops, 0, sizeof ops);
    ctl_proto_init(&p, &ops, NULL, 0, "00");
    CHECK(!ctl_proto_evictable(&p, 29999, 30));
    CHECK(ctl_proto_evictable(&p, 30000, 30));
    CHECK(!ctl_proto_evictable(&p, 9999, 10));
    CHECK(ctl_proto_evictable(&p, 10000, 10));
    CHECK(ctl_proto_evictable(&p, 3600u * 1000u, 3600));
    p.xfer.kind = CTL_XFER_PUT;
    CHECK(!ctl_proto_evictable(&p, 3600u * 1000u, 5));
}

static void test_stalled(void)
{
    ctl_proto_t p;
    ctl_ops_t ops;

    memset(&ops, 0, sizeof ops);
    ctl_proto_init(&p, &ops, NULL, 1, "00");
    CHECK(!ctl_proto_stalled(&p, CTL_STALL_LOGIN_MS, 0, 0));
    CHECK(ctl_proto_stalled(&p, CTL_STALL_LOGIN_MS + 1, 0, 0));
    p.authed = 1;
    CHECK(!ctl_proto_stalled(&p, 0, 0, CTL_STALL_IDLE_MS));
    CHECK(ctl_proto_stalled(&p, 0, 0, CTL_STALL_IDLE_MS + 1));
    p.events = 1;
    CHECK(!ctl_proto_stalled(&p, 0, 0, CTL_STALL_IDLE_MS + 1));
    p.events = 0;
    p.waiting = 1;
    CHECK(!ctl_proto_stalled(&p, 0, 0, CTL_STALL_IDLE_MS + 1));
    p.waiting = 0;
    p.line_len = 3;
    CHECK(!ctl_proto_stalled(&p, 0, CTL_STALL_LINE_MS, 0));
    CHECK(ctl_proto_stalled(&p, 0, CTL_STALL_LINE_MS + 1, 0));
    p.line_len = 0;
    p.xfer.kind = CTL_XFER_PUT;
    CHECK(!ctl_proto_stalled(&p, 0, 0, CTL_STALL_PUT_MS));
    CHECK(ctl_proto_stalled(&p, 0, 0, CTL_STALL_PUT_MS + 1));
    p.xfer.kind = CTL_XFER_GET;
    CHECK(!ctl_proto_stalled(&p, 0, 0, CTL_STALL_IDLE_MS * 2));
    ctl_proto_init(&p, &ops, NULL, 0, "00");
    CHECK(!ctl_proto_stalled(&p, CTL_STALL_LOGIN_MS * 2, 0, 0));
}

int main(void)
{
    test_tokenize();
    test_framing();
    test_session();
    test_login();
    test_auth();
    test_crc();
    test_backpressure();
    test_peek_pipelined();
    test_elkulator();
    test_run_control();
    test_owed_events();
    test_debugger();
    test_media();
    test_screen();
    test_conditions();
    test_menu();
    test_recover();
    test_swap();
    test_card_commands();
    test_evictable();
    test_stalled();
    if (failures != 0)
    {
        printf("%d failure(s)\n", failures);
        return 1;
    }
    printf("ctl proto tests passed\n");
    return 0;
}

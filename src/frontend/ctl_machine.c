#include "format.h"
#include <string.h>

#include "ctl_proto.h"

/* Machine commands, first the ones the Elkulator control channel has: regs,
 * peek, poke, watch, watched, key and shot, with the same arguments and
 * replies. */

#define PEEK_MAX 4096
#define PEEK_CHUNK 256
#define POKE_MAX 120

/* Appends one key=value to the health reply under way. */
static void health_extra(void *ctx, const char *key, const char *value)
{
    ctl_proto_t *p = ctx;

    ctl_out_printf(&p->out, " %s=%s", key, value);
}

static int cmd_health(ctl_proto_t *p, int argc, char **argv)
{
    ctl_health_t h;
    ctl_info_t info;
    int err;

    (void)argv;
    if (argc != 1)
    {
        return ctl_reply_err(p, CTL_E_ARG, "health");
    }
    if (p->ops->health == NULL)
    {
        return ctl_reply_err(p, CTL_E_NO_MACHINE, NULL);
    }
    memset(&h, 0, sizeof h);
    err = p->ops->health(p->user, &h);
    if (err != 0)
    {
        return ctl_reply_err(p, err, NULL);
    }
    memset(&info, 0, sizeof info);
    info.build = "unknown";
    if (p->ops->info != NULL)
    {
        p->ops->info(p->user, &info);
    }
    err = ctl_out_printf(&p->out,
                         "ok fields=%u busiest_ms=%u.%02u late_ms=%u.%02u "
                         "resyncs=%u underruns=%u clock_mhz=%u temp_c=%u "
                         "throttled=0x%x free_kb=%u uptime_s=%u window=%u "
                         "changed_fields=%u pages=%u sync=%s swaps=%u "
                         "shown_twice=%u dropped=%u vsync_period_us=%u "
                         "swap_latency_max_us=%u build=%s",
                         (unsigned)h.fields, (unsigned)(h.busiest_us / 1000u),
                         (unsigned)(h.busiest_us % 1000u / 10u),
                         (unsigned)(h.late_us / 1000u),
                         (unsigned)(h.late_us % 1000u / 10u),
                         (unsigned)h.resyncs, (unsigned)h.underruns,
                         (unsigned)h.clock_mhz, (unsigned)h.temp_c,
                         (unsigned)h.throttled, (unsigned)h.free_kb,
                         (unsigned)h.uptime_s, (unsigned)h.window,
                         (unsigned)h.changed_fields,
                         (unsigned)h.pages, h.vsync ? "vsync" : "timer",
                         (unsigned)h.swaps, (unsigned)h.shown_twice,
                         (unsigned)h.dropped, (unsigned)h.vsync_period_us,
                         (unsigned)h.swap_latency_max_us, info.build);
    if (err == 0 && p->ops->media != NULL && p->ops->media->health != NULL)
    {
        p->ops->media->health(p->user, health_extra, p);
    }
    return err == 0 ? ctl_out_put(&p->out, "\n", 1) : err;
}

static int cmd_regs(ctl_proto_t *p, int argc, char **argv)
{
    ctl_regs_t r;
    int err;

    if (argc > 2 || (argc == 2 && !ctl_streq(argv[1], "full")))
    {
        return ctl_reply_err(p, CTL_E_ARG, "regs [full]");
    }
    if (p->ops->regs == NULL || (err = p->ops->regs(p->user, &r)) != 0)
    {
        return ctl_reply_err(p, p->ops->regs == NULL ? CTL_E_NO_MACHINE : err,
                             NULL);
    }
    if (argc == 2)
    {
        return ctl_reply(p,
                         "ok pc=%04X a=%02X x=%02X y=%02X s=%02X p=%02X "
                         "cycles=%llu rom=%d",
                         r.pc, r.a, r.x, r.y, r.s, r.p,
                         (unsigned long long)r.cycles, r.rom);
    }
    return ctl_reply(p, "%04X %02X %02X %02X %02X", r.pc, r.a, r.x, r.y, r.s);
}

static int cmd_peek(ctl_proto_t *p, int argc, char **argv)
{
    static const char digits[] = "0123456789ABCDEF";
    acorn_space_t space;
    uint32_t addr;
    uint32_t len;
    int bank;
    int err;
    size_t queued;
    uint8_t buf[PEEK_CHUNK];
    char hex[PEEK_CHUNK * 2];

    if (argc != 3 || ctl_parse_dec(argv[2], &len) != 0 || len == 0)
    {
        return ctl_reply_err(p, CTL_E_ARG, "peek ADDR LEN");
    }
    if (len > PEEK_MAX)
    {
        return ctl_reply_err(p, CTL_E_LONG, NULL);
    }
    err = ctl_parse_address(argv[1], &space, &bank, &addr);
    if (err == 0 && p->ops->peek == NULL)
    {
        err = CTL_E_NO_MACHINE;
    }
    if (err == 0 && ctl_out_space(&p->out) < (size_t)len * 2 + 1)
    {
        err = CTL_E_BUSY; /* the client is not reading its replies */
    }
    queued = p->out.tail - p->out.head;
    for (uint32_t done = 0; err == 0 && done < len;)
    {
        uint32_t n = len - done < PEEK_CHUNK ? len - done : PEEK_CHUNK;

        err = p->ops->peek(p->user, space, bank, addr + done, buf, n);
        if (err != 0)
        {
            break;
        }
        for (uint32_t i = 0; i < n; i++)
        {
            hex[i * 2] = digits[buf[i] >> 4];
            hex[i * 2 + 1] = digits[buf[i] & 15];
        }
        if (ctl_out_put(&p->out, hex, n * 2) != 0)
        {
            err = CTL_E_BUSY;
        }
        done += n;
    }
    if (err != 0)
    {
        p->out.tail = p->out.head + queued; /* drop the part already queued */
        return ctl_reply_err(p, err, NULL);
    }
    return ctl_out_put(&p->out, "\n", 1);
}

static int cmd_poke(ctl_proto_t *p, int argc, char **argv)
{
    acorn_space_t space;
    uint32_t addr;
    int bank;
    int err;
    uint8_t buf[POKE_MAX];
    size_t n = 0;

    if (argc < 3)
    {
        return ctl_reply_err(p, CTL_E_ARG, "poke ADDR HEX...");
    }
    /* A word of one or two digits is a byte; a longer word is a run of bytes. */
    for (int i = 2; i < argc; i++)
    {
        const char *w = argv[i];
        size_t len = strlen(w);
        uint32_t v;
        char pair[3] = {0, 0, 0};

        if (len > 2 && (len & 1u) != 0)
        {
            return ctl_reply_err(p, CTL_E_ARG, "odd hex digits");
        }
        for (size_t k = 0; k < (len > 2 ? len : 1); k += 2)
        {
            pair[0] = w[k];
            pair[1] = len > 1 ? w[k + 1] : '\0';
            if (n == sizeof buf || ctl_parse_hex(pair, &v) != 0 || v > 255u ||
                pair[0] == '&' || pair[0] == '$')
            {
                return ctl_reply_err(p, CTL_E_ARG, "bad byte");
            }
            buf[n++] = (uint8_t)v;
        }
    }
    err = ctl_parse_address(argv[1], &space, &bank, &addr);
    if (err == 0 && p->ops->poke == NULL)
    {
        err = CTL_E_NO_MACHINE;
    }
    if (err == 0)
    {
        err = p->ops->poke(p->user, space, bank, addr, buf, n);
    }
    return err != 0 ? ctl_reply_err(p, err, NULL) : ctl_reply_ok(p);
}

#define FIND_SPAN 65536u
#define FIND_HITS 16
#define FIND_PATTERN 32

/* find ADDR LEN HEX: addresses of up to 16 occurrences of the byte pattern in
 * LEN bytes from ADDR, read in 4 KB passes that overlap by the pattern. */
static int cmd_find(ctl_proto_t *p, int argc, char **argv)
{
    acorn_space_t space;
    uint32_t addr;
    uint32_t len;
    int bank;
    int err;
    uint8_t pat[FIND_PATTERN];
    uint8_t buf[PEEK_MAX];
    size_t plen = strlen(argc == 4 ? argv[3] : "");
    uint32_t hits[FIND_HITS];
    int nhits = 0;
    uint32_t pos = 0;
    char line[FIND_HITS * 9 + 16];
    int n;

    if (argc != 4 || ctl_parse_dec(argv[2], &len) != 0 || len == 0 ||
        plen == 0 || (plen & 1u) != 0 || plen / 2 > FIND_PATTERN)
    {
        return ctl_reply_err(p, CTL_E_ARG, "find ADDR LEN HEXBYTES");
    }
    if (len > FIND_SPAN)
    {
        return ctl_reply_err(p, CTL_E_LONG, NULL);
    }
    for (size_t i = 0; i < plen; i += 2)
    {
        char pair[3] = {argv[3][i], argv[3][i + 1], 0};
        uint32_t v;

        if (ctl_parse_hex(pair, &v) != 0 || pair[0] == '&' || pair[0] == '$' ||
            pair[1] == 'x')
        {
            return ctl_reply_err(p, CTL_E_ARG, "bad byte");
        }
        pat[i / 2] = (uint8_t)v;
    }
    plen /= 2;
    err = ctl_parse_address(argv[1], &space, &bank, &addr);
    if (err == 0 && p->ops->peek == NULL)
    {
        err = CTL_E_NO_MACHINE;
    }
    while (err == 0 && pos + plen <= len && nhits < FIND_HITS)
    {
        uint32_t chunk = len - pos;

        if (chunk > PEEK_MAX)
        {
            chunk = PEEK_MAX;
        }
        err = p->ops->peek(p->user, space, bank, addr + pos, buf, chunk);
        for (uint32_t i = 0; err == 0 && i + plen <= chunk && nhits < FIND_HITS;
             i++)
        {
            if (memcmp(buf + i, pat, plen) == 0)
            {
                hits[nhits++] = addr + pos + i;
            }
        }
        if (chunk == len - pos)
        {
            break;
        }
        pos += chunk - (uint32_t)(plen - 1);
    }
    if (err != 0)
    {
        return ctl_reply_err(p, err, NULL);
    }
    n = bbc_snprintf(line, sizeof line, "ok %d", nhits);
    for (int i = 0; i < nhits; i++)
    {
        n += bbc_snprintf(line + n, sizeof line - (size_t)n, " %04X", hits[i]);
    }
    return ctl_reply(p, "%s", line);
}

static int cmd_watch(ctl_proto_t *p, int argc, char **argv)
{
    uint32_t addr;
    uint32_t len = 1;
    int rom = 0;
    int err;

    if (argc >= 2 && (ctl_streq(argv[1], "add") || ctl_streq(argv[1], "del") ||
                      ctl_streq(argv[1], "list") || ctl_streq(argv[1], "clear")))
    {
        return ctl_watch_extended(p, argc, argv);
    }
    if (argc >= 2 && ctl_parse_hex(argv[1], &addr) == 0 && addr <= 0xFFFFu)
    {
        if (argc > 2 && ctl_streq(argv[argc - 1], "rom"))
        {
            rom = 1;
            argc--;
        }
        if (argc == 3 && (ctl_parse_dec(argv[2], &len) != 0 || len == 0 ||
                          addr + len > 0x10000u))
        {
            return ctl_reply_err(p, CTL_E_ARG, "bad length");
        }
        if (argc <= 3)
        {
            err = p->ops->watch_set == NULL
                      ? CTL_E_NO_MACHINE
                      : p->ops->watch_set(p->user, (uint16_t)addr,
                                          (uint16_t)len, rom);
            return err != 0 ? ctl_reply_err(p, err, NULL) : ctl_reply_ok(p);
        }
    }
    return ctl_reply_err(p, CTL_E_ARG, "watch ADDR [LEN] [rom]");
}

static int cmd_watched(ctl_proto_t *p, int argc, char **argv)
{
    ctl_watch_hit_t hits[CTL_WATCH_HITS];
    uint32_t total = 0;
    int n;
    char line[CTL_WATCH_HITS * 16 + 16];
    int at;

    (void)argc;
    (void)argv;
    if (p->ops->watched == NULL)
    {
        return ctl_reply_err(p, CTL_E_NO_MACHINE, NULL);
    }
    n = p->ops->watched(p->user, hits, &total);
    at = bbc_snprintf(line, sizeof line, "%u", (unsigned)total);
    for (int i = 0; i < n; i++)
    {
        at += bbc_snprintf(line + at, sizeof line - (size_t)at, " %04X:%04X:%02X",
                       hits[i].addr, hits[i].pc, hits[i].value);
    }
    return ctl_reply(p, "%s", line);
}

/* Allegro 4 key codes, as the Elkulator control channel takes them, mapped
 * to the machine's key names. */
static const char *allegro_name(uint32_t code)
{
    static const char *const fkeys[] = {"f1", "f2", "f3", "f4", "f5", "f6",
                                        "f7", "f8", "f9", "f10", "f11", "f12"};
    static char one[2];

    if (code >= 1 && code <= 26)
    {
        one[0] = (char)('a' + code - 1);
    }
    else if (code >= 27 && code <= 36)
    {
        one[0] = (char)('0' + code - 27);
    }
    else if (code >= 37 && code <= 46)
    {
        one[0] = (char)('0' + code - 37);
    }
    else if (code >= 47 && code <= 58)
    {
        return fkeys[code - 47];
    }
    else
    {
        static const struct
        {
            uint8_t code;
            const char *name;
        } named[] = {{59, "escape"}, {63, "delete"}, {64, "tab"},
                     {67, "return"}, {75, "space"},  {82, "left"},
                     {83, "right"},  {84, "up"},     {85, "down"},
                     {91, "return"}, {115, "shift"}, {116, "shift"},
                     {117, "ctrl"},  {118, "ctrl"},  {126, "caps_lock"}};
        static const struct
        {
            uint8_t code;
            char ch;
        } punct[] = {{60, '`'}, {61, '-'}, {62, '='}, {65, '['}, {66, ']'},
                     {68, ';'}, {69, '\''}, {70, '\\'}, {71, '\\'}, {72, ','},
                     {73, '.'}, {74, '/'}};

        for (size_t i = 0; i < sizeof named / sizeof named[0]; i++)
        {
            if (named[i].code == code)
            {
                return named[i].name;
            }
        }
        for (size_t i = 0; i < sizeof punct / sizeof punct[0]; i++)
        {
            if (punct[i].code == code)
            {
                one[0] = punct[i].ch;
                one[1] = '\0';
                return one;
            }
        }
        return NULL;
    }
    one[1] = '\0';
    return one;
}

/* A signed decimal within -32768 to 32767. */
static int parse_axis(const char *text, int16_t *out)
{
    int neg = text[0] == '-';
    uint32_t v;

    if (ctl_parse_dec(text + neg, &v) != 0 || v > (neg ? 32768u : 32767u))
    {
        return -1;
    }
    *out = (int16_t)(neg ? -(int32_t)v : (int32_t)v);
    return 0;
}

/* joy PORT X Y BUTTONS, or joy PORT off. */
static int cmd_joy(ctl_proto_t *p, int argc, char **argv)
{
    uint32_t port;
    uint32_t buttons = 0;
    joy_stick_t stick;
    int release = argc == 3 && strcmp(argv[2], "off") == 0;

    memset(&stick, 0, sizeof stick);
    if ((argc != 5 && !release) || ctl_parse_dec(argv[1], &port) != 0 ||
        port < 1u || port > 2u ||
        (!release && (parse_axis(argv[2], &stick.x) != 0 ||
                      parse_axis(argv[3], &stick.y) != 0 ||
                      ctl_parse_dec(argv[4], &buttons) != 0 || buttons > 3u)))
    {
        return ctl_reply_err(p, CTL_E_ARG, "joy PORT X Y BUTTONS|off");
    }
    stick.buttons = (uint8_t)buttons;
    return p->ops->joy == NULL
               ? ctl_reply_err(p, CTL_E_NO_MACHINE, NULL)
               : p->ops->joy(p->user, (int)port - 1, release, &stick) != 0
                     ? ctl_reply_err(p, CTL_E_ARG, NULL)
                     : ctl_reply_ok(p);
}

/* mouse move DX DY, or mouse button N down|up. */
static int cmd_mouse(ctl_proto_t *p, int argc, char **argv)
{
    int err;

    if (argc == 4 && strcmp(argv[1], "move") == 0)
    {
        int16_t dx;
        int16_t dy;

        if (parse_axis(argv[2], &dx) != 0 || parse_axis(argv[3], &dy) != 0)
        {
            return ctl_reply_err(p, CTL_E_ARG, "mouse move DX DY");
        }
        err = p->ops->mouse_move == NULL
                  ? CTL_E_NO_MACHINE
                  : p->ops->mouse_move(p->user, dx, dy);
    }
    else if (argc == 4 && strcmp(argv[1], "button") == 0)
    {
        uint32_t n;
        int down = strcmp(argv[3], "down") == 0;

        if (ctl_parse_dec(argv[2], &n) != 0 || n < 1u || n > 3u ||
            (!down && strcmp(argv[3], "up") != 0))
        {
            return ctl_reply_err(p, CTL_E_ARG, "mouse button N down|up");
        }
        err = p->ops->mouse_button == NULL
                  ? CTL_E_NO_MACHINE
                  : p->ops->mouse_button(p->user, (int)n, down);
    }
    else
    {
        return ctl_reply_err(p, CTL_E_ARG,
                             "mouse move DX DY | mouse button N down|up");
    }
    return err != 0 ? ctl_reply_err(p, err, err == CTL_E_UNSUPPORTED
                                                ? "no mouse fitted"
                                                : NULL)
                    : ctl_reply_ok(p);
}

/* Split text at sep into n decimal fields. */
static int parse_fields(const char *text, char sep, unsigned *out, int n)
{
    int i;

    for (i = 0; i < n; i++)
    {
        uint32_t v = 0;
        int digits = 0;

        for (; *text >= '0' && *text <= '9'; text++, digits++)
        {
            v = v * 10u + (uint32_t)(*text - '0');
            if (v > 9999u)
            {
                return -1;
            }
        }
        if (digits == 0)
        {
            return -1;
        }
        out[i] = v;
        if (i + 1 < n)
        {
            if (*text != sep)
            {
                return -1;
            }
            text++;
        }
    }
    return *text == '\0' ? 0 : -1;
}

/* rtc, or rtc set YYYY-MM-DD HH:MM:SS. The reply names where the clock came
 * from. */
static int cmd_rtc(ctl_proto_t *p, int argc, char **argv)
{
    unsigned f[6];
    int err;

    if (argc == 4 && ctl_streq(argv[1], "set"))
    {
        if (parse_fields(argv[2], '-', f, 3) != 0 ||
            parse_fields(argv[3], ':', f + 3, 3) != 0)
        {
            return ctl_reply_err(p, CTL_E_ARG, "rtc set YYYY-MM-DD HH:MM:SS");
        }
        err = p->ops->rtc_set == NULL ? CTL_E_NO_MACHINE
                                      : p->ops->rtc_set(p->user, f);
        return err != 0 ? ctl_reply_err(p, err, "no clock or date out of range")
                        : ctl_reply_ok(p);
    }
    if (argc != 1)
    {
        return ctl_reply_err(p, CTL_E_ARG, "rtc [set YYYY-MM-DD HH:MM:SS]");
    }
    err = p->ops->rtc_get == NULL ? CTL_E_NO_MACHINE
                                  : p->ops->rtc_get(p->user, f);
    if (err != 0)
    {
        return ctl_reply_err(p, err, "no clock");
    }
    if (p->ops->clock_source != NULL)
    {
        return ctl_reply(p, "ok date=%04u-%02u-%02u time=%02u:%02u:%02u source=%s",
                         f[0], f[1], f[2], f[3], f[4], f[5],
                         p->ops->clock_source(p->user));
    }
    return ctl_reply(p, "ok date=%04u-%02u-%02u time=%02u:%02u:%02u", f[0], f[1],
                     f[2], f[3], f[4], f[5]);
}

static int cmd_key(ctl_proto_t *p, int argc, char **argv)
{
    uint32_t code;
    uint32_t down;
    const char *name;
    char lower[24];
    int err;

    if (argc != 3 || ctl_parse_dec(argv[2], &down) != 0 || down > 1u)
    {
        return ctl_reply_err(p, CTL_E_ARG, "key CODE|NAME 0|1");
    }
    if (ctl_parse_dec(argv[1], &code) == 0)
    {
        name = allegro_name(code);
    }
    else
    {
        size_t n = strlen(argv[1]);

        if (n >= sizeof lower)
        {
            return ctl_reply_err(p, CTL_E_ARG, "bad key");
        }
        for (size_t i = 0; i <= n; i++)
        {
            char c = argv[1][i];

            lower[i] = c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
        }
        name = lower;
    }
    if (name == NULL)
    {
        return ctl_reply_err(p, CTL_E_ARG, "unknown key");
    }
    err = p->ops->key == NULL ? CTL_E_NO_MACHINE
                              : p->ops->key(p->user, name, (int)down);
    return err != 0 ? ctl_reply_err(p, err, NULL) : ctl_reply_ok(p);
}

static int cmd_shot(ctl_proto_t *p, int argc, char **argv)
{
    int err;

    if (argc != 2)
    {
        return ctl_reply_err(p, CTL_E_ARG, "shot FILE");
    }
    err = p->ops->shot == NULL ? CTL_E_UNSUPPORTED
                               : p->ops->shot(p->user, argv[1]);
    return err != 0 ? ctl_reply_err(p, err, NULL) : ctl_reply_ok(p);
}

static int cmd_status(ctl_proto_t *p, int argc, char **argv)
{
    ctl_info_t info;
    ctl_regs_t r;

    (void)argc;
    (void)argv;
    memset(&info, 0, sizeof info);
    info.machine = "none";
    if (p->ops->info != NULL)
    {
        p->ops->info(p->user, &info);
    }
    memset(&r, 0, sizeof r);
    if (p->ops->regs != NULL)
    {
        (void)p->ops->regs(p->user, &r);
    }
    return ctl_reply(p, "ok model=%s state=%s pc=%04X fields=%u", info.machine,
                     info.paused != 0 ? "paused" : "running", r.pc,
                     (unsigned)info.fields);
}

#define HW_TEXT_MAX (ACORN_HW_MAX * 28)

/* hw [via|crtc|ula|paging|all]: one `group.name=VALUE` line per register,
 * values in hex. Reads have no side effects. */
static int cmd_hw(ctl_proto_t *p, int argc, char **argv)
{
    static acorn_hw_reg_t regs[ACORN_HW_MAX];
    static char out[HW_TEXT_MAX];
    const char *group = NULL;
    size_t used = 0;
    int n;

    if (argc > 2 || (argc == 2 && !ctl_streq(argv[1], "all") &&
                     !ctl_streq(argv[1], "via") && !ctl_streq(argv[1], "crtc") &&
                     !ctl_streq(argv[1], "ula") && !ctl_streq(argv[1], "paging")))
    {
        return ctl_reply_err(p, CTL_E_ARG, "hw [via|crtc|ula|paging|all]");
    }
    if (p->ops->hw_state == NULL)
    {
        return ctl_reply_err(p, CTL_E_NO_MACHINE, NULL);
    }
    if (argc == 2 && !ctl_streq(argv[1], "all"))
    {
        group = argv[1];
    }
    n = p->ops->hw_state(p->user, group, regs);
    if (n < 0)
    {
        return ctl_reply_err(p, -n, NULL);
    }
    for (int i = 0; i < n; i++)
    {
        used += (size_t)bbc_snprintf(out + used, sizeof out - used, "%s=%X\n",
                                     regs[i].name, (unsigned)regs[i].value);
    }
    return ctl_reply_data(p, out, used > 0 ? used - 1 : 0);
}

/* log get [N] | log last [clear]
 * get answers the last N lines (default 40, at most 200) of what the kernel
 * logged, as much as fits. last answers the record a panic left on the card
 * and `clear` deletes it, so it is listed as a problem only until read. */
#define LOG_REPLY 3600
#define LOG_LINES_DEFAULT 40u
#define LOG_LINES_MAX 200u

static int cmd_log(ctl_proto_t *p, int argc, char **argv)
{
    const ctl_log_ops_t *l = p->ops->log;
    char text[LOG_REPLY];
    uint32_t n = LOG_LINES_DEFAULT;
    int len;

    if (l == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, NULL);
    }
    if (argc >= 2 && ctl_streq(argv[1], "get") && argc <= 3 &&
        (argc == 2 || (ctl_parse_dec(argv[2], &n) == 0 && n >= 1 &&
                       n <= LOG_LINES_MAX)))
    {
        len = l->tail(p->user, n, text, sizeof text);
    }
    else if (argc >= 2 && ctl_streq(argv[1], "last") &&
             (argc == 2 || (argc == 3 && ctl_streq(argv[2], "clear"))))
    {
        len = l->crash(p->user, text, sizeof text, argc == 3);
        if (len == 0)
        {
            return ctl_reply_err(p, CTL_E_NOT_FOUND, "no crash record");
        }
    }
    else
    {
        return ctl_reply_err(p, CTL_E_ARG, "log get [N(1-200)] | last [clear]");
    }
    if (len < 0)
    {
        return ctl_reply_err(p, -len, NULL);
    }
    while (len > 0 && text[len - 1] == '\n')
    {
        len--;
    }
    return ctl_reply_data(p, text, (size_t)len);
}

const ctl_command_t ctl_machine_commands[] = {
    {"log", cmd_log, 0},
    {"hw", cmd_hw, 0},
    {"status", cmd_status, 0}, {"regs", cmd_regs, 0},
    {"health", cmd_health, 0},
    {"peek", cmd_peek, 0},     {"poke", cmd_poke, 0},
    {"find", cmd_find, 0},
    {"watch", cmd_watch, 0},   {"watched", cmd_watched, 0},
    {"key", cmd_key, 0},       {"shot", cmd_shot, 0},
    {"joy", cmd_joy, 0},
    {"mouse", cmd_mouse, 0},
    {"rtc", cmd_rtc, 0},
    {NULL, NULL, 0}};

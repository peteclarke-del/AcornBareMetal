#include "ctl_talk.h"

/* The screen text and menu commands, and the screenshot transfer including
 * the connection that drops mid-capture. */

#define PREFIX(p, text, pre) (strncmp(ctl_talk((p), (text)), (pre), strlen(pre)) == 0)
#define EXACT(p, text, want) (strcmp(ctl_talk((p), (text)), (want)) == 0)

static char shown[200];
static int text_err;
static int begun, ended;
static ctl_screen_t last_which;
static int begin_err;
static int menu_open = 1;
static int menu_err;
static int menu_rows = 3;
static char keys[64];
static int opens, closes;

static int s_text(void *u, char *out, size_t cap)
{
    (void)u;
    snprintf(out, cap, "%s", shown);
    return text_err;
}

static int s_begin(void *u, ctl_screen_t which, unsigned slot, unsigned *w,
                   unsigned *h)
{
    (void)u;
    (void)slot;
    last_which = which;
    if (begin_err != 0)
    {
        return begin_err;
    }
    begun++;
    *w = 4;
    *h = 2;
    return 0;
}

static void s_row(void *u, unsigned slot, unsigned y, uint8_t *rgb)
{
    (void)u;
    (void)slot;
    for (unsigned x = 0; x < 4; x++)
    {
        rgb[x * 3] = (uint8_t)(y * 100 + 1);
        rgb[x * 3 + 1] = (uint8_t)(x + 1);
        rgb[x * 3 + 2] = 7;
    }
}

static void s_end(void *u, unsigned slot)
{
    (void)u;
    (void)slot;
    ended++;
}

static unsigned field_clock;
static int frozen;

static unsigned s_field(void *u)
{
    (void)u;
    return frozen ? field_clock : ++field_clock;
}

static const ctl_screen_ops_t screen = {s_begin, s_row, s_end, s_field};

static int mn_state(void *u, ctl_menu_info_t *info, int first, int max,
                    ctl_menu_row_fn emit, void *ctx)
{
    (void)u;
    (void)first;
    if (menu_err != 0)
    {
        return menu_err;
    }
    info->open = menu_open;
    info->cursor = 1;
    info->rows = menu_rows;
    info->first = 0;
    snprintf(info->title, sizeof info->title, "Main\tmenu");
    for (int i = 0; i < menu_rows && i < max; i++)
    {
        emit(ctx, i, i == 1 ? "so" : "", "Item\n", "val\tue");
    }
    return 0;
}

static int mn_open(void *u)
{
    (void)u;
    opens++;
    return menu_err;
}

static int mn_close(void *u)
{
    (void)u;
    closes++;
    return menu_err;
}

static int mn_key(void *u, const char *name)
{
    (void)u;
    if (strcmp(name, "bad") == 0)
    {
        return CTL_E_ARG;
    }
    strncat(keys, name, sizeof keys - strlen(keys) - 2);
    strcat(keys, ",");
    return 0;
}

static const ctl_menu_ops_t menu = {mn_state, mn_open, mn_close, mn_key};
static ctl_ops_t ops = {.screen = &screen, .menu = &menu, .screen_text = s_text};
static ctl_ops_t bare;

static void test_text(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    snprintf(shown, sizeof shown, "READY   \n>   \n\n  \n");
    CHECK(EXACT(&p, "screen text\n", "data 10\nREADY\n>\n\n\n\n"));
    snprintf(shown, sizeof shown, "   ");
    CHECK(EXACT(&p, "screen text\n", "data 0\n\n"));
    text_err = CTL_E_BUSY;
    CHECK(PREFIX(&p, "screen text\n", "err 6"));
    text_err = 0;
    CHECK(PREFIX(&p, "screen\n", "err 2 screen shot|burst|text"));
    CHECK(PREFIX(&p, "screen text now\n", "err 2"));
    ctl_proto_init(&p, &bare, NULL, 0, NULL);
    CHECK(PREFIX(&p, "screen text\n", "err 13"));
    CHECK(PREFIX(&p, "screen shot\n", "err 13"));
}

/* A burst takes one copy per field and names the field of each. */
static void test_burst(void)
{
    ctl_proto_t p;
    const char *all;
    const char *at;
    int headers = 0;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(PREFIX(&p, "screen burst 0\n", "err 2"));
    CHECK(PREFIX(&p, "screen burst 17\n", "err 2"));
    CHECK(PREFIX(&p, "screen burst x\n", "err 2"));
    CHECK(PREFIX(&p, "screen burst 2 bmp\n", "err 2"));
    begun = ended = 0;
    CHECK(strcmp(ctl_talk(&p, "screen burst 3 display png x\n"), "err 2 screen burst N(1-16) [frame|display] [ppm|png]\n") == 0);
    /* The reply waits until every copy is held. */
    CHECK(strcmp(ctl_talk(&p, "screen burst 3 display ppm\n"), "") == 0);
    CHECK(last_which == CTL_SCREEN_DISPLAY && begun == 1);
    /* No copy is taken while the field has not moved on. */
    frozen = 1;
    for (int i = 0; i < 5; i++)
    {
        ctl_proto_pump(&p);
    }
    CHECK(begun == 1);
    frozen = 0;
    all = ctl_pump_all(&p);
    CHECK(strncmp(all, "data 35 w=4 h=2 fmt=ppm field=", 30) == 0);
    for (at = all; (at = strstr(at, "field=")) != NULL; at++)
    {
        headers++;
    }
    CHECK(headers == 3);
    CHECK(begun == 3 && ended == 3 && p.xfer.kind == CTL_XFER_NONE);

    /* A refusal part way ends the burst and frees the screen. */
    begun = ended = 0;
    CHECK(PREFIX(&p, "screen burst 4\n", ""));
    begin_err = CTL_E_BUSY;
    all = ctl_pump_all(&p);
    CHECK(strstr(all, "err 6") != NULL);
    begin_err = 0;
    CHECK(begun == 1 && ended == 1 && p.xfer.kind == CTL_XFER_NONE);
    CHECK(PREFIX(&p, "screen shot\n", "data "));
    ctl_screen_abort(&p);
    CHECK(ended == 2);
}

static void test_shot(void)
{
    ctl_proto_t p, q;
    const char *all;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    ctl_proto_init(&q, &ops, NULL, 0, NULL);
    begun = ended = 0;
    CHECK(PREFIX(&p, "screen shot frame ppm\n", "data 35 w=4 h=2 fmt=ppm\n"));
    CHECK(PREFIX(&q, "screen shot\n", "err 6"));
    all = ctl_pump_all(&p);
    CHECK(strncmp(all, "P6\n4 2\n255\n", 11) == 0);
    CHECK((uint8_t)all[13] == 7 && (uint8_t)all[11 + 12] == 101 &&
          (uint8_t)all[11 + 12 + 3 + 1] == 2);
    CHECK(begun == 1 && ended == 1);

    /* The screen is free again; a dropped connection gives it back. */
    CHECK(PREFIX(&p, "screen shot display\n", "data "));
    CHECK(begun == 2 && ended == 1);
    ctl_screen_abort(&q);
    CHECK(ended == 1);
    ctl_screen_abort(&p);
    CHECK(ended == 2 && p.xfer.kind == CTL_XFER_NONE);
    ctl_screen_pump(&p);

    begin_err = CTL_E_BUSY;
    CHECK(PREFIX(&p, "screen shot\n", "err 6"));
    begin_err = 0;
    CHECK(PREFIX(&p, "screen shot frame bogus\n", "err 2"));
    CHECK(PREFIX(&p, "screen shot nowhere\n", "err 2"));
}

static void test_menu(void)
{
    ctl_proto_t p;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(EXACT(&p, "menu state\n",
                "data 60 open=1 cursor=1 rows=3 first=0 shown=3\n"
                "Main menu\n0\t\tItem \tval ue\n1\tso\tItem \tval ue\n2\t\tItem \tval ue\n\n"));
    menu_open = 0;
    CHECK(EXACT(&p, "menu state\n", "data 0 open=0\n\n"));
    menu_open = 1;
    menu_err = CTL_E_BUSY;
    CHECK(PREFIX(&p, "menu state\n", "err 6"));
    CHECK(PREFIX(&p, "menu open\n", "err 6"));
    CHECK(PREFIX(&p, "menu close\n", "err 6"));
    menu_err = 0;
    opens = closes = 0;
    CHECK(EXACT(&p, "menu open\n", "ok\n") && opens == 1);
    CHECK(EXACT(&p, "menu close\n", "ok\n") && closes == 1);
    CHECK(EXACT(&p, "menu key down down enter\n", "ok\n"));
    CHECK(strcmp(keys, "down,down,enter,") == 0);
    CHECK(PREFIX(&p, "menu key up bad down\n", "err 2"));
    CHECK(strcmp(keys, "down,down,enter,up,") == 0);
    CHECK(PREFIX(&p, "menu key 1 2 3 4 5 6 7 8 9\n", "err 2 menu state"));
    CHECK(PREFIX(&p, "menu key\n", "err 2"));
    CHECK(PREFIX(&p, "menu\n", "err 2"));
    ctl_proto_init(&p, &bare, NULL, 0, NULL);
    CHECK(PREFIX(&p, "menu state\n", "err 13"));
}

int main(void)
{
    test_text();
    test_shot();
    test_burst();
    test_menu();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("ctl screen tests passed\n");
    return 0;
}

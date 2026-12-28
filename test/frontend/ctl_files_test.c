#include "ctl_talk.h"

#include <stdlib.h>

/* The file commands over an in-memory card with switches for the failures a
 * real card has: a full card, a failing write, a file that shrinks, a path the
 * machine holds. */

#define MAX_FILES 64
#define MAX_DATA 6000

typedef struct
{
    char name[64];
    uint8_t is_dir;
    uint8_t used;
    uint32_t size;
    uint8_t data[MAX_DATA];
} file_t;

static file_t fs[MAX_FILES];
static char open_name[64];
static uint32_t open_size;
static uint8_t open_data[MAX_DATA];
static uint32_t open_got;
static int writing;
static uint64_t free_bytes = 1u << 20;
static int fail_write;
static int fail_read;
static int fail_sync;
static const char *held_path;
static int rebooted;
static int flushed;
static int list_error;

static file_t *find(const char *name)
{
    for (int i = 0; i < MAX_FILES; i++)
        if (fs[i].used && strcmp(fs[i].name, name) == 0)
            return &fs[i];
    return NULL;
}

static file_t *add(const char *name, int is_dir, const void *data, size_t n)
{
    for (int i = 0; i < MAX_FILES; i++)
    {
        if (!fs[i].used)
        {
            snprintf(fs[i].name, sizeof fs[i].name, "%s", name);
            fs[i].used = 1;
            fs[i].is_dir = (uint8_t)is_dir;
            fs[i].size = (uint32_t)n;
            if (n != 0)
                memcpy(fs[i].data, data, n);
            return &fs[i];
        }
    }
    return NULL;
}

static int c_list(void *u, const char *path, ctl_dir_emit_t emit, void *ctx)
{
    size_t n = strlen(path);

    (void)u;
    if (list_error != 0)
        return list_error;
    for (int i = 0; i < MAX_FILES; i++)
    {
        ctl_dirent_t e;
        const char *rest;

        if (!fs[i].used)
            continue;
        if (n == 0)
            rest = strchr(fs[i].name, '/') == NULL ? fs[i].name : NULL;
        else if (strncmp(fs[i].name, path, n) == 0 && fs[i].name[n] == '/' &&
                 strchr(fs[i].name + n + 1, '/') == NULL)
            rest = fs[i].name + n + 1;
        else
            rest = NULL;
        if (rest == NULL)
            continue;
        memset(&e, 0, sizeof e);
        snprintf(e.name, sizeof e.name, "%s", rest);
        e.size = fs[i].size;
        e.is_dir = fs[i].is_dir;
        if (emit(ctx, &e) != 0)
            break;
    }
    return 0;
}

static int c_stat(void *u, const char *path, ctl_dirent_t *out)
{
    file_t *f = path[0] == '\0' ? NULL : find(path);

    (void)u;
    if (path[0] == '\0')
    {
        memset(out, 0, sizeof *out);
        out->is_dir = 1;
        return 0;
    }
    if (f == NULL)
        return CTL_E_NOT_FOUND;
    memset(out, 0, sizeof *out);
    snprintf(out->name, sizeof out->name, "%s", f->name);
    out->size = f->size;
    out->is_dir = f->is_dir;
    return 0;
}

static int c_read(void *u, const char *path, uint64_t off, void *buf, size_t len)
{
    file_t *f = find(path);

    (void)u;
    if (fail_read != 0 || f == NULL || off >= f->size)
        return fail_read != 0 ? -1 : 0;
    if (off + len > f->size)
        len = f->size - (size_t)off;
    memcpy(buf, f->data + off, len);
    return (int)len;
}

static int c_write_open(void *u, const char *path, uint64_t size)
{
    (void)u;
    if (size > MAX_DATA)
        return CTL_E_CARD;
    snprintf(open_name, sizeof open_name, "%s", path);
    open_size = (uint32_t)size;
    open_got = 0;
    writing = 1;
    return 0;
}

static int c_write(void *u, const void *data, size_t len)
{
    (void)u;
    if (fail_write != 0)
        return CTL_E_CARD;
    memcpy(open_data + open_got, data, len);
    open_got += (uint32_t)len;
    return 0;
}

static int c_write_close(void *u, int commit)
{
    file_t *f;

    (void)u;
    writing = 0;
    if (!commit)
        return 0;
    f = find(open_name);
    if (f == NULL)
        f = add(open_name, 0, NULL, 0);
    if (f == NULL)
        return CTL_E_CARD;
    memcpy(f->data, open_data, open_got);
    f->size = open_got;
    (void)open_size;
    return 0;
}

static int c_remove(void *u, const char *path)
{
    file_t *f = find(path);

    (void)u;
    if (f == NULL)
        return CTL_E_NOT_FOUND;
    f->used = 0;
    return 0;
}

static int c_rename(void *u, const char *from, const char *to)
{
    file_t *f = find(from);

    (void)u;
    if (f == NULL)
        return CTL_E_NOT_FOUND;
    if (find(to) != NULL)
        return CTL_E_REFUSED;
    snprintf(f->name, sizeof f->name, "%s", to);
    return 0;
}

static int c_mkdir(void *u, const char *path)
{
    (void)u;
    if (find(path) != NULL)
        return CTL_E_REFUSED;
    return add(path, 1, NULL, 0) != NULL ? 0 : CTL_E_CARD;
}

static int c_free(void *u, uint64_t *bytes)
{
    (void)u;
    *bytes = free_bytes;
    return 0;
}

static const char *c_held(void *u, const char *path)
{
    (void)u;
    return held_path != NULL && strcmp(path, held_path) == 0 ? "in use" : NULL;
}

static void c_flush(void *u, const char *path)
{
    (void)u;
    (void)path;
    flushed++;
}

static int c_sync(void *u)
{
    (void)u;
    return fail_sync != 0 ? CTL_E_CARD : 0;
}

static void c_reboot(void *u)
{
    (void)u;
    rebooted++;
}

static ctl_card_ops_t card = {.list = c_list,
                              .stat = c_stat,
                              .read = c_read,
                              .write_open = c_write_open,
                              .write = c_write,
                              .write_close = c_write_close,
                              .remove = c_remove,
                              .rename = c_rename,
                              .make_dir = c_mkdir,
                              .free_space = c_free,
                              .held = c_held,
                              .flush = c_flush,
                              .sync = c_sync,
                              .reboot = c_reboot};
static ctl_ops_t ops = {.card = &card};

static void reset(void)
{
    memset(fs, 0, sizeof fs);
    writing = 0;
    free_bytes = 1u << 20;
    fail_write = fail_read = fail_sync = list_error = 0;
    held_path = NULL;
    rebooted = flushed = 0;
    card.firmware_ok = 0;
    card.reboot = c_reboot;
    card.sync = c_sync;
    card.free_space = c_free;
    card.held = c_held;
    card.flush = c_flush;
}

#define PREFIX(p, text, pre) (strncmp(ctl_talk((p), (text)), (pre), strlen(pre)) == 0)

static void test_no_card(void)
{
    static const ctl_ops_t none = {0};
    ctl_proto_t p;

    reset();
    ctl_proto_init(&p, &none, NULL, 0, NULL);
    CHECK(PREFIX(&p, "ls\n", "err 13 no card"));
    CHECK(PREFIX(&p, "stat a\n", "err 13"));
    CHECK(PREFIX(&p, "put a 1\n", "err 13"));
    CHECK(PREFIX(&p, "df\n", "err 13"));
    ctl_files_abort(&p);
}

static void test_ls_and_stat(void)
{
    ctl_proto_t p;
    char name[16];

    reset();
    add("a.txt", 0, "hello", 5);
    add("games", 1, NULL, 0);
    add("games/b.ssd", 0, "xy", 2);
    ctl_proto_init(&p, &ops, NULL, 0, NULL);

    CHECK(strcmp(ctl_talk(&p, "ls\n"),
                 "data 29\n# next=0\na.txt\t5\tf\ngames\t0\td\n\n") == 0);
    CHECK(strstr(ctl_talk(&p, "ls games\n"), "b.ssd\t2\tf\n") != NULL);
    /* SKIP passes over entries. */
    CHECK(strstr(ctl_talk(&p, "ls \"\" 1\n"), "a.txt") == NULL);
    CHECK(PREFIX(&p, "ls \"\" x\n", "err 2"));
    CHECK(PREFIX(&p, "ls ../x\n", "err 10 path refused"));
    list_error = CTL_E_NOT_FOUND;
    CHECK(PREFIX(&p, "ls nodir\n", "err 7"));
    list_error = 0;

    CHECK(strcmp(ctl_talk(&p, "stat a.txt\n"), "ok size=5 type=f\n") == 0);
    CHECK(strcmp(ctl_talk(&p, "stat games\n"), "ok size=0 type=d\n") == 0);
    CHECK(strcmp(ctl_talk(&p, "stat \"\"\n"), "ok size=0 type=d\n") == 0);
    CHECK(PREFIX(&p, "stat nope\n", "err 7"));
    CHECK(PREFIX(&p, "stat\n", "err 2 stat PATH"));
    CHECK(PREFIX(&p, "stat /etc\n", "err 10"));

    /* A long folder lists a page and says where the next starts. */
    for (int i = 0; i < 40; i++)
    {
        snprintf(name, sizeof name, "game%02d.ssd", i);
        add(name, 0, "z", 1);
    }
    {
        const char *r = ctl_talk(&p, "ls\n");
        const char *next = strstr(r, "# next=");

        CHECK(next != NULL);
        CHECK(next != NULL && atoi(next + 7) >= 0);
    }
}

static void test_get_and_crc(void)
{
    static uint8_t big[5000];
    ctl_proto_t p;
    const char *r;

    reset();
    for (size_t i = 0; i < sizeof big; i++)
        big[i] = (uint8_t)(i % 251 + 1);
    add("a.txt", 0, "123456789", 9);
    add("big.bin", 0, big, sizeof big);
    add("games", 1, NULL, 0);
    ctl_proto_init(&p, &ops, NULL, 0, NULL);

    CHECK(strcmp(ctl_talk(&p, "get a.txt\n"), "data 9\n") == 0);
    r = ctl_pump_all(&p);
    CHECK(strcmp(r, "123456789\n") == 0);
    CHECK(flushed == 1);

    ctl_talk(&p, "get a.txt 3 4\n");
    CHECK(strcmp(ctl_pump_all(&p), "4567\n") == 0);
    /* An offset past the end gives an empty file, a short length trims. */
    CHECK(strcmp(ctl_talk(&p, "get a.txt 99\n"), "data 0\n") == 0);
    CHECK(strcmp(ctl_pump_all(&p), "\n") == 0);
    ctl_talk(&p, "get a.txt 0 99\n");
    CHECK(strcmp(ctl_pump_all(&p), "123456789\n") == 0);

    /* The CRC-32 check value of "123456789" is CBF43926. */
    CHECK(strcmp(ctl_talk(&p, "crc a.txt\n"), "") == 0);
    CHECK(strcmp(ctl_pump_all(&p), "ok crc=CBF43926 size=9\n") == 0);

    /* A file over several chunks arrives whole. */
    ctl_talk(&p, "get big.bin\n");
    r = ctl_pump_all(&p);
    CHECK(strlen(r) == 5001 && memcmp(r, big, 5000) == 0 && r[5000] == '\n');
    ctl_talk(&p, "crc big.bin\n");
    {
        char want[64];

        snprintf(want, sizeof want, "ok crc=%08X size=5000\n",
                 (unsigned)ctl_crc32_update(0, big, sizeof big));
        CHECK(strcmp(ctl_pump_all(&p), want) == 0);
    }

    CHECK(PREFIX(&p, "get games\n", "err 2 is a directory"));
    CHECK(PREFIX(&p, "get nope\n", "err 7"));
    CHECK(PREFIX(&p, "get a.txt x\n", "err 2 bad offset"));
    CHECK(PREFIX(&p, "get a.txt 0 x\n", "err 2 bad length"));
    CHECK(PREFIX(&p, "get\n", "err 2 get PATH"));
    CHECK(PREFIX(&p, "get a b c d\n", "err 2"));
    CHECK(PREFIX(&p, "crc a b\n", "err 2 crc PATH"));
    CHECK(PREFIX(&p, "get config/acorn.ini\n", "err 10 protected file"));
    CHECK(PREFIX(&p, "get config/wpa_supplicant.conf\n", "err 10 protected"));

    /* While a get runs no new command is taken. */
    CHECK(PREFIX(&p, "get big.bin\n", "data 5000"));
    CHECK(ctl_proto_receive(&p, (const uint8_t *)"stat a.txt\n", 11) == 0);
    ctl_files_abort(&p);
    CHECK(p.xfer.kind == CTL_XFER_NONE);
}

static void test_get_failure_closes(void)
{
    ctl_proto_t p;

    reset();
    add("a.txt", 0, "123456789", 9);
    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    ctl_talk(&p, "get a.txt\n");
    fail_read = 1;
    ctl_pump_all(&p);
    /* The size was announced, so the stream cannot be honoured. */
    CHECK(p.closing == 1 && p.xfer.kind == CTL_XFER_NONE);
}

static void test_put(void)
{
    ctl_proto_t p;
    file_t *f;

    reset();
    add("games", 1, NULL, 0);
    add("old.txt", 0, "old", 3);
    ctl_proto_init(&p, &ops, NULL, 0, NULL);

    CHECK(strcmp(ctl_talk(&p, "put new.txt 9\n"), "ok go\n") == 0);
    CHECK(PREFIX(&p, "123456789",
                 "ok size=9 crc=CBF43926"));
    f = find("new.txt");
    CHECK(f != NULL && f->size == 9 && memcmp(f->data, "123456789", 9) == 0);

    /* Replace, with a CRC the data matches. */
    CHECK(strcmp(ctl_talk(&p, "put old.txt 9 cbf43926\n"), "ok go\n") == 0);
    CHECK(PREFIX(&p, "123456789", "ok size=9"));
    CHECK(find("old.txt")->size == 9);

    /* A wrong CRC leaves the old file. */
    CHECK(strcmp(ctl_talk(&p, "put old.txt 3 0\n"), "ok go\n") == 0);
    CHECK(PREFIX(&p, "abc", "err 10 crc mismatch"));
    CHECK(find("old.txt")->size == 9 && writing == 0);

    /* Sent in pieces, and a command line after the data. */
    CHECK(strcmp(ctl_talk(&p, "put piece.txt 6\n"), "ok go\n") == 0);
    CHECK(strcmp(ctl_talk(&p, "abc"), "") == 0);
    CHECK(PREFIX(&p, "def", "ok size=6"));
    CHECK(strncmp(ctl_talk(&p, "put z.txt 2\nabping\n"), "ok go\nok size=2", 15) == 0);

    /* An empty file finishes at once. */
    CHECK(PREFIX(&p, "put empty.txt 0\n", "ok size=0 crc=00000000"));
    CHECK(find("empty.txt") != NULL);

    CHECK(PREFIX(&p, "put games 3\n", "err 10 is a folder"));
    CHECK(PREFIX(&p, "put\n", "err 2 put PATH SIZE"));
    CHECK(PREFIX(&p, "put a x\n", "err 2"));
    CHECK(PREFIX(&p, "put a 1 zz\n", "err 2"));
    CHECK(PREFIX(&p, "put a 1 0 0\n", "err 2"));
    CHECK(PREFIX(&p, "put ../a 1\n", "err 10 path refused"));
    CHECK(PREFIX(&p, "put config/acorn.ini 1\n", "err 10 protected"));
    CHECK(PREFIX(&p, "put kernel8.img 1\n", "err 10 firmware files are guarded"));
    CHECK(PREFIX(&p, "put sub/ok.txt 1\n", "ok go"));
    ctl_files_abort(&p);
    CHECK(writing == 0);

    /* The machine holds a file: no change. */
    held_path = "old.txt";
    CHECK(PREFIX(&p, "put old.txt 1\n", "err 6 in use"));
    CHECK(PREFIX(&p, "rm old.txt\n", "err 6 in use"));
    CHECK(PREFIX(&p, "mv old.txt other.txt\n", "err 6 in use"));
    CHECK(PREFIX(&p, "mv other.txt old.txt\n", "err 6 in use"));
    held_path = NULL;

    /* Space is checked before anything is opened. */
    free_bytes = 4;
    CHECK(PREFIX(&p, "put big.txt 5\n", "err 9 not enough space"));
    CHECK(writing == 0);
    card.free_space = NULL;
    CHECK(PREFIX(&p, "put big.txt 5\n", "ok go"));
    ctl_files_abort(&p);
}

static void test_put_failures(void)
{
    ctl_proto_t p;

    reset();
    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(PREFIX(&p, "put x 100000\n", "err 9"));
    CHECK(strcmp(ctl_talk(&p, "put x 4\n"), "ok go\n") == 0);
    fail_write = 1;
    CHECK(PREFIX(&p, "abcd", "err 9"));
    CHECK(writing == 0 && p.xfer.kind == CTL_XFER_NONE);
    CHECK(find("x") == NULL);
    fail_write = 0;
    CHECK(PREFIX(&p, "ping\n", "ok"));

    /* A firmware file may be written when the card allows it. */
    card.firmware_ok = 1;
    CHECK(PREFIX(&p, "put kernel8.img 1\n", "ok go"));
    ctl_files_abort(&p);
}

static void test_changes(void)
{
    ctl_proto_t p;

    reset();
    add("a.txt", 0, "a", 1);
    add("games", 1, NULL, 0);
    add("games/g.ssd", 0, "g", 1);
    ctl_proto_init(&p, &ops, NULL, 0, NULL);

    CHECK(strcmp(ctl_talk(&p, "rm a.txt\n"), "ok\n") == 0);
    CHECK(find("a.txt") == NULL);
    CHECK(PREFIX(&p, "rm a.txt\n", "err 7"));
    CHECK(PREFIX(&p, "rm\n", "err 2 rm PATH"));
    CHECK(PREFIX(&p, "rm config\n", "err 10 protected"));
    CHECK(PREFIX(&p, "rm ../x\n", "err 10 path refused"));
    CHECK(strcmp(ctl_talk(&p, "rmdir games/g.ssd\n"), "ok\n") == 0);

    CHECK(strcmp(ctl_talk(&p, "mkdir saves\n"), "ok\n") == 0);
    CHECK(find("saves") != NULL && find("saves")->is_dir);
    CHECK(PREFIX(&p, "mkdir saves\n", "err 10"));
    CHECK(PREFIX(&p, "mkdir\n", "err 2 mkdir PATH"));
    CHECK(PREFIX(&p, "mkdir config/x\n", "ok"));
    CHECK(PREFIX(&p, "mkdir kernel8.img\n", "err 10"));

    CHECK(strcmp(ctl_talk(&p, "mv saves saved\n"), "ok\n") == 0);
    CHECK(find("saved") != NULL);
    CHECK(PREFIX(&p, "mv saved\n", "err 2 mv FROM TO"));
    CHECK(PREFIX(&p, "mv nope other\n", "err 7"));
    CHECK(PREFIX(&p, "mv saved saved/in\n", "err 10 cannot move a folder"));
    CHECK(PREFIX(&p, "mv SAVED saved/in\n", "err 10 cannot move a folder"));
    /* Names that only share a prefix are fine. */
    CHECK(strcmp(ctl_talk(&p, "mv saved saved2\n"), "ok\n") == 0);
    CHECK(PREFIX(&p, "mv saved2 ../x\n", "err 10 path refused"));
    CHECK(PREFIX(&p, "mv saved2 config/acorn.ini\n", "err 10 protected"));
}

static void test_df_sync_reboot(void)
{
    ctl_proto_t p;

    reset();
    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    CHECK(strcmp(ctl_talk(&p, "df\n"), "ok free=1048576\n") == 0);
    free_bytes = 1ull << 40;
    CHECK(strcmp(ctl_talk(&p, "df\n"), "ok free=4294967295\n") == 0);
    card.free_space = NULL;
    CHECK(PREFIX(&p, "df\n", "err 13"));

    CHECK(strcmp(ctl_talk(&p, "sync\n"), "ok\n") == 0);
    fail_sync = 1;
    CHECK(PREFIX(&p, "sync\n", "err 9"));
    card.sync = NULL;
    CHECK(strcmp(ctl_talk(&p, "sync\n"), "ok\n") == 0);

    CHECK(PREFIX(&p, "reboot\n", "err 10 reboot is guarded"));
    CHECK(rebooted == 0);
    card.firmware_ok = 1;
    card.reboot = NULL;
    CHECK(PREFIX(&p, "reboot\n", "err 13 no reboot"));
    card.reboot = c_reboot;
    CHECK(strcmp(ctl_talk(&p, "reboot\n"), "ok\n") == 0);
    CHECK(rebooted == 1 && p.closing == 1);
}

static int logged;

static void log_line(const char *line)
{
    (void)line;
    logged++;
}

/* Leftovers of an interrupted put: an old file with no new one goes back, an
 * old file beside a whole new one goes, a new file never swapped in goes,
 * and folders are searched. */
static void test_recover(void)
{
    reset();
    add("a.txt.putold", 0, "old", 3);
    add("b.txt", 0, "new", 3);
    add("b.txt.putold", 0, "old", 3);
    add("c.txt", 0, "keep", 4);
    add("c.txt.putnew", 0, "half", 4);
    add("d", 1, NULL, 0);
    add("d/e.ssd.PUTOLD", 0, "old", 3);
    logged = 0;

    ctl_recover_old(&card, NULL, log_line);
    CHECK(find("a.txt") != NULL && find("a.txt.putold") == NULL);
    CHECK(find("b.txt") != NULL && memcmp(find("b.txt")->data, "new", 3) == 0);
    CHECK(find("b.txt.putold") == NULL);
    CHECK(find("c.txt.putnew") == NULL && find("c.txt") != NULL);
    CHECK(find("d/e.ssd") != NULL && find("d/e.ssd.PUTOLD") == NULL);
    CHECK(logged == 2);

    /* More leftovers than one pass holds. */
    reset();
    for (int i = 0; i < 30; i++)
    {
        char n[40];

        snprintf(n, sizeof n, "f%02d.putnew", i);
        add(n, 0, "x", 1);
    }
    ctl_recover_old(&card, NULL, NULL);
    CHECK(find("f00.putnew") == NULL && find("f29.putnew") == NULL);

    ctl_recover_old(NULL, NULL, NULL);
}

int main(void)
{
    test_no_card();
    test_ls_and_stat();
    test_get_and_crc();
    test_get_failure_closes();
    test_put();
    test_put_failures();
    test_changes();
    test_df_sync_reboot();
    test_recover();
    if (failures != 0)
    {
        printf("%d failures\n", failures);
        return 1;
    }
    printf("ctl files tests passed\n");
    return 0;
}

/* Card file commands: ls stat get crc put rm mv mkdir rmdir df sync. The
 * card is reached through ctl_card_ops_t; transfers move one chunk per
 * ctl_proto_pump or received buffer so the machine's next field is never
 * far away. */
#include <string.h>

#include "ctl_path.h"
#include "ctl_proto.h"
#include "format.h"

#define CHUNK 2048

static uint32_t crc_table[256];
static int crc_ready;

uint32_t ctl_crc32_update(uint32_t crc, const void *data, size_t len)
{
    const uint8_t *p = data;

    if (!crc_ready)
    {
        for (uint32_t i = 0; i < 256; i++)
        {
            uint32_t c = i;

            for (int k = 0; k < 8; k++)
            {
                c = (c & 1u) != 0 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            }
            crc_table[i] = c;
        }
        crc_ready = 1;
    }
    crc = ~crc;
    for (size_t i = 0; i < len; i++)
    {
        crc = crc_table[(crc ^ p[i]) & 0xFF] ^ (crc >> 8);
    }
    return ~crc;
}

static const ctl_card_ops_t *card(ctl_proto_t *p)
{
    return p->ops != NULL ? p->ops->card : NULL;
}

static int need_card(ctl_proto_t *p)
{
    if (card(p) == NULL)
    {
        ctl_reply_err(p, CTL_E_UNSUPPORTED, "no card");
        return -1;
    }
    if (p->xfer.kind != CTL_XFER_NONE)
    {
        ctl_reply_err(p, CTL_E_BUSY, "transfer in progress");
        return -1;
    }
    return 0;
}

static int error_reply(ctl_proto_t *p, int err)
{
    return ctl_reply_err(p, err, NULL);
}

static int check_path(ctl_proto_t *p, const char *path, int allow_root)
{
    if (ctl_path_check(path, allow_root) != 0)
    {
        ctl_reply_err(p, CTL_E_REFUSED, "path refused");
        return -1;
    }
    return 0;
}

/* Firmware files are guarded unless the card ops say otherwise. */
static int may_change(ctl_proto_t *p, const char *path)
{
    if (ctl_path_protected(path))
    {
        ctl_reply_err(p, CTL_E_REFUSED, "protected file");
        return 0;
    }
    if (ctl_path_class(path) == CTL_PATH_FIRMWARE && card(p)->firmware_ok == 0)
    {
        ctl_reply_err(p, CTL_E_REFUSED, "firmware files are guarded");
        return 0;
    }
    if (card(p)->held != NULL)
    {
        const char *why = card(p)->held(p->user, path);

        if (why != NULL)
        {
            ctl_reply_err(p, CTL_E_BUSY, why);
            return 0;
        }
    }
    return 1;
}

/* ls ------------------------------------------------------------------ */

typedef struct
{
    char buf[CTL_REPLY_RESERVE - 128];
    size_t used;
    uint32_t skip;
    uint32_t index;
    uint32_t next; /* index of the first entry that did not fit, or 0 */
} ls_t;

static int ls_emit(void *ctx, const ctl_dirent_t *e)
{
    ls_t *l = ctx;
    char line[96];
    int n;

    if (l->index++ < l->skip)
    {
        return 0;
    }
    n = bbc_snprintf(line, sizeof line, "%s\t%u\t%s\n", e->name,
                     (unsigned)e->size, e->is_dir != 0 ? "d" : "f");
    if (l->next != 0 || l->used + (size_t)n >= sizeof l->buf)
    {
        l->next = l->index - 1u;
        return 1;
    }
    memcpy(l->buf + l->used, line, (size_t)n);
    l->used += (size_t)n;
    return 0;
}

static int cmd_ls(ctl_proto_t *p, int argc, char **argv)
{
    static ls_t l;
    const char *path = argc > 1 ? argv[1] : "";
    int err;
    char head[32];
    int hn;

    if (need_card(p) != 0 || check_path(p, path, 1) != 0)
    {
        return 0;
    }
    memset(&l, 0, sizeof l);
    if (argc > 2 && ctl_parse_dec(argv[2], &l.skip) != 0)
    {
        return ctl_reply_err(p, CTL_E_ARG, "ls [PATH [SKIP]]");
    }
    err = card(p)->list(p->user, path, ls_emit, &l);
    if (err != 0)
    {
        return error_reply(p, err);
    }
    hn = bbc_snprintf(head, sizeof head, "# next=%u\n", (unsigned)l.next);
    if (ctl_out_printf(&p->out, "data %u\n", (unsigned)(l.used + (size_t)hn)) < 0)
    {
        return -1;
    }
    ctl_out_put(&p->out, head, (size_t)hn);
    ctl_out_put(&p->out, l.buf, l.used);
    return ctl_out_put(&p->out, "\n", 1);
}

static int cmd_stat(ctl_proto_t *p, int argc, char **argv)
{
    ctl_dirent_t e;
    int err;

    if (argc != 2)
    {
        return ctl_reply_err(p, CTL_E_ARG, "stat PATH");
    }
    if (need_card(p) != 0 || check_path(p, argv[1], 1) != 0)
    {
        return 0;
    }
    err = card(p)->stat(p->user, argv[1], &e);
    if (err != 0)
    {
        return error_reply(p, err);
    }
    return ctl_reply(p, "ok size=%u type=%s", (unsigned)e.size,
                     e.is_dir != 0 ? "d" : "f");
}

/* get, crc ------------------------------------------------------------ */

static int start_read(ctl_proto_t *p, int argc, char **argv, int kind)
{
    ctl_dirent_t e;
    uint32_t off = 0;
    uint32_t len;
    int err;

    if (argc < 2 || argc > (kind == CTL_XFER_GET ? 4 : 2))
    {
        return ctl_reply_err(p, CTL_E_ARG, kind == CTL_XFER_GET
                                                ? "get PATH [OFFSET [LENGTH]]"
                                                : "crc PATH");
    }
    if (need_card(p) != 0 || check_path(p, argv[1], 0) != 0)
    {
        return 0;
    }
    if (ctl_path_protected(argv[1]))
    {
        return ctl_reply_err(p, CTL_E_REFUSED, "protected file");
    }
    if (card(p)->flush != NULL)
    {
        card(p)->flush(p->user, argv[1]);
    }
    err = card(p)->stat(p->user, argv[1], &e);
    if (err != 0)
    {
        return error_reply(p, err);
    }
    if (e.is_dir != 0)
    {
        return ctl_reply_err(p, CTL_E_ARG, "is a directory");
    }
    if (argc > 2 && ctl_parse_dec(argv[2], &off) != 0)
    {
        return ctl_reply_err(p, CTL_E_ARG, "bad offset");
    }
    if (off > e.size)
    {
        off = e.size;
    }
    len = e.size - off;
    if (argc > 3)
    {
        uint32_t want;

        if (ctl_parse_dec(argv[3], &want) != 0)
        {
            return ctl_reply_err(p, CTL_E_ARG, "bad length");
        }
        if (want < len)
        {
            len = want;
        }
    }
    memset(&p->xfer, 0, sizeof p->xfer);
    p->xfer.kind = (uint8_t)kind;
    p->xfer.remaining = len;
    p->xfer.total = len;
    p->xfer.offset = off;
    bbc_snprintf(p->xfer.path, sizeof p->xfer.path, "%s", argv[1]);
    if (kind == CTL_XFER_GET)
    {
        return ctl_out_printf(&p->out, "data %u\n", (unsigned)len);
    }
    return 0;
}

static int cmd_get(ctl_proto_t *p, int argc, char **argv)
{
    return start_read(p, argc, argv, CTL_XFER_GET);
}

static int cmd_crc(ctl_proto_t *p, int argc, char **argv)
{
    return start_read(p, argc, argv, CTL_XFER_CRC);
}

/* put ----------------------------------------------------------------- */

static int cmd_put(ctl_proto_t *p, int argc, char **argv)
{
    uint32_t size;
    uint32_t expect = 0;
    uint64_t space = 0;
    ctl_dirent_t have;
    int err;

    if (argc < 3 || argc > 4 || ctl_parse_dec(argv[2], &size) != 0 ||
        (argc == 4 && ctl_parse_hex(argv[3], &expect) != 0))
    {
        return ctl_reply_err(p, CTL_E_ARG, "put PATH SIZE [CRC32]");
    }
    if (need_card(p) != 0 || check_path(p, argv[1], 0) != 0 ||
        !may_change(p, argv[1]))
    {
        return 0;
    }
    if (card(p)->stat(p->user, argv[1], &have) == 0 && have.is_dir != 0)
    {
        return ctl_reply_err(p, CTL_E_REFUSED, "is a folder");
    }
    if (card(p)->free_space != NULL &&
        card(p)->free_space(p->user, &space) == 0 && space < size)
    {
        return ctl_reply_err(p, CTL_E_CARD, "not enough space");
    }
    err = card(p)->write_open(p->user, argv[1], size);
    if (err != 0)
    {
        return error_reply(p, err);
    }
    memset(&p->xfer, 0, sizeof p->xfer);
    p->xfer.kind = CTL_XFER_PUT;
    p->xfer.remaining = size;
    p->xfer.total = size;
    p->xfer.expect = expect;
    p->xfer.have_expect = argc == 4;
    bbc_snprintf(p->xfer.path, sizeof p->xfer.path, "%s", argv[1]);
    if (size == 0)
    {
        ctl_files_finish_put(p);
        return 0;
    }
    return ctl_reply(p, "ok go");
}

void ctl_files_finish_put(ctl_proto_t *p)
{
    uint32_t crc = p->xfer.crc;
    int match = p->xfer.have_expect == 0 || p->xfer.expect == crc;
    int err = card(p)->write_close(p->user, match);
    uint32_t total = (uint32_t)p->xfer.total;

    p->xfer.kind = CTL_XFER_NONE;
    if (!match)
    {
        ctl_reply_err(p, CTL_E_REFUSED, "crc mismatch");
    }
    else if (err != 0)
    {
        error_reply(p, err);
    }
    else
    {
        ctl_reply(p, "ok size=%u crc=%08X", (unsigned)total, (unsigned)crc);
    }
}

size_t ctl_files_put_data(ctl_proto_t *p, const uint8_t *data, size_t len)
{
    size_t n = len;
    int err;

    if (n > p->xfer.remaining)
    {
        n = (size_t)p->xfer.remaining;
    }
    if (n > CHUNK)
    {
        n = CHUNK;
    }
    err = card(p)->write(p->user, data, n);
    if (err != 0)
    {
        card(p)->write_close(p->user, 0);
        p->xfer.kind = CTL_XFER_NONE;
        error_reply(p, err);
        return len;
    }
    p->xfer.crc = ctl_crc32_update(p->xfer.crc, data, n);
    p->xfer.remaining -= n;
    if (p->xfer.remaining == 0)
    {
        ctl_files_finish_put(p);
    }
    return n;
}

void ctl_files_abort(ctl_proto_t *p)
{
    ctl_basic_abort(p);
    ctl_screen_abort(p);
    if (p->xfer.kind == CTL_XFER_PUT && card(p) != NULL)
    {
        card(p)->write_close(p->user, 0);
    }
    p->xfer.kind = CTL_XFER_NONE;
}

/* Called by the transport each pass: moves one chunk of a get or crc. */
void ctl_proto_pump(ctl_proto_t *p)
{
    uint8_t buf[CHUNK];
    size_t n;
    int got;

    ctl_proto_flush_owed(p);

    if (p->xfer.kind == CTL_XFER_BASIC_GET)
    {
        ctl_basic_pump(p);
        return;
    }
    if (p->xfer.kind == CTL_XFER_SHOT)
    {
        ctl_screen_pump(p);
        return;
    }
    if ((p->xfer.kind != CTL_XFER_GET && p->xfer.kind != CTL_XFER_CRC) ||
        card(p) == NULL)
    {
        return;
    }
    if (p->xfer.remaining > 0)
    {
        if (p->xfer.kind == CTL_XFER_GET && ctl_out_space(&p->out) < CHUNK + 8)
        {
            return;
        }
        n = p->xfer.remaining < CHUNK ? (size_t)p->xfer.remaining : CHUNK;
        got = card(p)->read(p->user, p->xfer.path, p->xfer.offset, buf, n);
        if (got <= 0)
        {
            /* The file shrank or the card failed: the count already sent
             * cannot be honoured, so the connection must go. */
            p->xfer.kind = CTL_XFER_NONE;
            p->closing = 1;
            return;
        }
        p->xfer.offset += (uint64_t)got;
        p->xfer.remaining -= (uint64_t)got;
        p->xfer.crc = ctl_crc32_update(p->xfer.crc, buf, (size_t)got);
        if (p->xfer.kind == CTL_XFER_GET)
        {
            ctl_out_put(&p->out, buf, (size_t)got);
        }
    }
    if (p->xfer.remaining == 0 && ctl_out_space(&p->out) >= 64)
    {
        if (p->xfer.kind == CTL_XFER_GET)
        {
            ctl_out_put(&p->out, "\n", 1);
        }
        else
        {
            ctl_reply(p, "ok crc=%08X size=%u", (unsigned)p->xfer.crc,
                      (unsigned)p->xfer.total);
        }
        p->xfer.kind = CTL_XFER_NONE;
    }
}

/* Changes ------------------------------------------------------------- */

static int cmd_rm(ctl_proto_t *p, int argc, char **argv)
{
    int err;

    if (argc != 2)
    {
        return ctl_reply_err(p, CTL_E_ARG, "rm PATH");
    }
    if (need_card(p) != 0 || check_path(p, argv[1], 0) != 0 ||
        !may_change(p, argv[1]))
    {
        return 0;
    }
    err = card(p)->remove(p->user, argv[1]);
    return err != 0 ? error_reply(p, err) : ctl_reply_ok(p);
}

static int cmd_mv(ctl_proto_t *p, int argc, char **argv)
{
    int err;

    if (argc != 3)
    {
        return ctl_reply_err(p, CTL_E_ARG, "mv FROM TO");
    }
    if (need_card(p) != 0 || check_path(p, argv[1], 0) != 0 ||
        check_path(p, argv[2], 0) != 0)
    {
        return 0;
    }
    if (!may_change(p, argv[1]) || !may_change(p, argv[2]))
    {
        return 0;
    }
    {
        char from[CTL_PATH_MAX + 2];
        char to[CTL_PATH_MAX + 1];
        size_t n;

        ctl_path_fold(argv[1], from, sizeof from - 1);
        ctl_path_fold(argv[2], to, sizeof to);
        n = strlen(from);
        from[n] = '/';
        if (strncmp(to, from, n + 1) == 0)
        {
            return ctl_reply_err(p, CTL_E_REFUSED, "cannot move a folder into itself");
        }
    }
    err = card(p)->rename(p->user, argv[1], argv[2]);
    return err != 0 ? error_reply(p, err) : ctl_reply_ok(p);
}

static int cmd_mkdir(ctl_proto_t *p, int argc, char **argv)
{
    int err;

    if (argc != 2)
    {
        return ctl_reply_err(p, CTL_E_ARG, "mkdir PATH");
    }
    if (need_card(p) != 0 || check_path(p, argv[1], 0) != 0 ||
        !may_change(p, argv[1]))
    {
        return 0;
    }
    err = card(p)->make_dir(p->user, argv[1]);
    return err != 0 ? error_reply(p, err) : ctl_reply_ok(p);
}

static int cmd_df(ctl_proto_t *p, int argc, char **argv)
{
    uint64_t bytes = 0;
    int err;

    (void)argc;
    (void)argv;
    if (need_card(p) != 0)
    {
        return 0;
    }
    err = card(p)->free_space != NULL ? card(p)->free_space(p->user, &bytes)
                                      : CTL_E_UNSUPPORTED;
    return err != 0 ? error_reply(p, err)
                    : ctl_reply(p, "ok free=%u", (unsigned)(bytes > 0xFFFFFFFFu
                                                                ? 0xFFFFFFFFu
                                                                : bytes));
}

static int cmd_sync(ctl_proto_t *p, int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (need_card(p) != 0)
    {
        return 0;
    }
    if (card(p)->sync != NULL)
    {
        int err = card(p)->sync(p->user);

        if (err != 0)
        {
            return error_reply(p, err);
        }
    }
    return ctl_reply_ok(p);
}

static int cmd_reboot(ctl_proto_t *p, int argc, char **argv)
{
    (void)argc;
    (void)argv;
    if (need_card(p) != 0)
    {
        return 0;
    }
    if (card(p)->firmware_ok == 0)
    {
        return ctl_reply_err(p, CTL_E_REFUSED, "reboot is guarded");
    }
    if (card(p)->reboot == NULL)
    {
        return ctl_reply_err(p, CTL_E_UNSUPPORTED, "no reboot here");
    }
    card(p)->reboot(p->user);
    p->closing = 1;
    return ctl_reply_ok(p);
}

const ctl_command_t ctl_files_commands[] = {
    {"ls", cmd_ls, 0},       {"stat", cmd_stat, 0}, {"get", cmd_get, 0},
    {"crc", cmd_crc, 0},     {"put", cmd_put, 0},   {"rm", cmd_rm, 0},
    {"rmdir", cmd_rm, 0},    {"mv", cmd_mv, 0},     {"mkdir", cmd_mkdir, 0},
    {"df", cmd_df, 0},       {"sync", cmd_sync, 0}, {"reboot", cmd_reboot, 0},
    {NULL, NULL, 0}};

/* Interrupted puts -------------------------------------------------------*/

#define RECOVER_DEPTH 4
#define RECOVER_SLOTS 24

typedef struct
{
    char name[64];
    uint8_t is_dir;
} recover_entry_t;

typedef struct
{
    recover_entry_t e[RECOVER_SLOTS];
    int n;
    int skip;  /* matching entries to pass over first */
    int more;  /* a matching entry was left for the next pass */
} recover_dir_t;

static int has_suffix(const char *name, const char *suffix)
{
    size_t n = strlen(name);
    size_t k = strlen(suffix);
    size_t i;

    if (n <= k)
        return 0;
    for (i = 0; i < k; i++)
    {
        char c = name[n - k + i];

        if ((c >= 'A' && c <= 'Z' ? c + 32 : c) != suffix[i])
            return 0;
    }
    return 1;
}

static int recover_emit(void *ctx, const ctl_dirent_t *entry)
{
    recover_dir_t *d = ctx;

    if (!entry->is_dir && !has_suffix(entry->name, CTL_PUT_OLD_SUFFIX) &&
        !has_suffix(entry->name, CTL_PUT_NEW_SUFFIX))
        return 0;
    if (d->skip > 0)
    {
        d->skip--;
    }
    else if (d->n < RECOVER_SLOTS)
    {
        memcpy(d->e[d->n].name, entry->name, sizeof entry->name);
        d->e[d->n].is_dir = entry->is_dir;
        d->n++;
    }
    else
    {
        d->more = 1;
    }
    return 0;
}

/* Walks one folder in passes of RECOVER_SLOTS entries. A restored or removed
 * leftover stops matching, a folder or a failed restore stays, so each pass
 * skips only those. */
static void recover_dir(const ctl_card_ops_t *card, void *user, const char *dir,
                        int depth, ctl_recover_log_t log)
{
    static recover_dir_t found[RECOVER_DEPTH];
    recover_dir_t *d = &found[depth];
    char path[CTL_PATH_MAX + 1];
    char base[CTL_PATH_MAX + 1];
    char text[CTL_PATH_MAX + 48];
    int skip = 0;

    do
    {
        d->n = 0;
        d->more = 0;
        d->skip = skip;
        if (card->list(user, dir, recover_emit, d) != 0)
            return;
        for (int i = 0; i < d->n; i++)
        {
            const recover_entry_t *e = &d->e[i];
            ctl_dirent_t have;

            bbc_snprintf(path, sizeof path, "%s%s%s", dir, dir[0] ? "/" : "", e->name);
            if (e->is_dir)
            {
                skip++;
                if (depth + 1 < RECOVER_DEPTH)
                    recover_dir(card, user, path, depth + 1, log);
                continue;
            }
            if (has_suffix(path, CTL_PUT_NEW_SUFFIX))
            {
                /* A replace that never finished swapping in: the file it
                 * would replace is intact or under its .putold name. */
                if (card->remove(user, path) != 0)
                    skip++;
                continue;
            }
            bbc_snprintf(base, sizeof base, "%s", path);
            base[strlen(base) - strlen(CTL_PUT_OLD_SUFFIX)] = '\0';
            if (card->stat(user, base, &have) != 0)
            {
                if (card->rename(user, path, base) == 0)
                {
                    if (log != NULL)
                    {
                        bbc_snprintf(text, sizeof text, "control: recovered %s from %s",
                                     base, path);
                        log(text);
                    }
                }
                else
                {
                    skip++;
                }
            }
            else if (card->remove(user, path) != 0)
            {
                /* The new file is whole (a rename is atomic): the put only
                 * missed deleting the old one. */
                skip++;
            }
        }
    } while (d->more);
}

void ctl_recover_old(const ctl_card_ops_t *card, void *user, ctl_recover_log_t log)
{
    if (card != NULL && card->list != NULL && card->stat != NULL &&
        card->rename != NULL && card->remove != NULL)
        recover_dir(card, user, "", 0, log);
}

int ctl_swap_in(const ctl_swap_ops_t *ops, void *user, const char *temp,
                const char *final)
{
    char old[CTL_PATH_MAX + 16];
    int aside;
    int r;

    bbc_snprintf(old, sizeof old, "%s" CTL_PUT_OLD_SUFFIX, final);
    (void)ops->unlink(user, old);
    aside = ops->rename(user, final, old);
    if (aside != 0 && aside != ops->no_file)
        return aside;
    r = ops->rename(user, temp, final);
    if (r != 0)
    {
        if (aside == 0)
            (void)ops->rename(user, old, final);
        return r;
    }
    if (aside == 0)
        (void)ops->unlink(user, old);
    return 0;
}

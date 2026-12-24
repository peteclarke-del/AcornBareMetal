/* The card operations over a directory, for the host test server. */
#include "ctl_host_card.h"

#include "ctl_proto.h"

#include <dirent.h>
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>

static const char *root;
static FILE *out_file;
static char out_part[600];
static char out_final[600];

void ctl_host_card_root(const char *path)
{
    root = path;
}

static void full(const char *path, char *out, size_t cap)
{
    snprintf(out, cap, "%s/%s", root, path);
}

static int map_errno(void)
{
    return errno == ENOENT ? CTL_E_NOT_FOUND : CTL_E_CARD;
}

static int c_list(void *user, const char *path, ctl_dir_emit_t emit, void *ctx)
{
    char dir[600];
    DIR *d;
    struct dirent *e;

    (void)user;
    full(path, dir, sizeof dir);
    d = opendir(dir);
    if (d == NULL)
    {
        return map_errno();
    }
    while ((e = readdir(d)) != NULL)
    {
        ctl_dirent_t entry;
        char file[900];
        struct stat st;

        if (strcmp(e->d_name, ".") == 0 || strcmp(e->d_name, "..") == 0 ||
            strlen(e->d_name) >= sizeof entry.name)
        {
            continue;
        }
        snprintf(file, sizeof file, "%s/%s", dir, e->d_name);
        if (stat(file, &st) != 0)
        {
            continue;
        }
        memset(&entry, 0, sizeof entry);
        memcpy(entry.name, e->d_name, strlen(e->d_name));
        entry.size = (uint32_t)st.st_size;
        entry.is_dir = S_ISDIR(st.st_mode) ? 1 : 0;
        if (emit(ctx, &entry) != 0)
        {
            break;
        }
    }
    closedir(d);
    return 0;
}

static int c_stat(void *user, const char *path, ctl_dirent_t *out)
{
    char file[600];
    struct stat st;

    (void)user;
    full(path, file, sizeof file);
    if (stat(file, &st) != 0)
    {
        return map_errno();
    }
    memset(out, 0, sizeof *out);
    out->size = (uint32_t)st.st_size;
    out->is_dir = S_ISDIR(st.st_mode) ? 1 : 0;
    return 0;
}

static int c_read(void *user, const char *path, uint64_t offset, void *buf,
                  size_t len)
{
    char file[600];
    FILE *f;
    size_t n;

    (void)user;
    full(path, file, sizeof file);
    f = fopen(file, "rb");
    if (f == NULL)
    {
        return -1;
    }
    fseek(f, (long)offset, SEEK_SET);
    n = fread(buf, 1, len, f);
    fclose(f);
    return (int)n;
}

static int c_write_open(void *user, const char *path, uint64_t size)
{
    (void)user;
    (void)size;
    if (out_file != NULL)
    {
        return CTL_E_BUSY;
    }
    full(path, out_final, sizeof out_final);
    snprintf(out_part, sizeof out_part, "%s.part", out_final);
    out_file = fopen(out_part, "wb");
    return out_file != NULL ? 0 : map_errno();
}

static int c_write(void *user, const void *data, size_t len)
{
    (void)user;
    return fwrite(data, 1, len, out_file) == len ? 0 : CTL_E_CARD;
}

static int c_write_close(void *user, int commit)
{
    int err = 0;

    (void)user;
    if (out_file == NULL)
    {
        return 0;
    }
    fclose(out_file);
    out_file = NULL;
    if (commit)
    {
        err = rename(out_part, out_final) == 0 ? 0 : map_errno();
    }
    else
    {
        unlink(out_part);
    }
    return err;
}

static int c_remove(void *user, const char *path)
{
    char file[600];

    (void)user;
    full(path, file, sizeof file);
    return (unlink(file) == 0 || rmdir(file) == 0) ? 0 : map_errno();
}

static int c_rename(void *user, const char *from, const char *to)
{
    char a[600];
    char b[600];

    (void)user;
    full(from, a, sizeof a);
    full(to, b, sizeof b);
    return rename(a, b) == 0 ? 0 : map_errno();
}

static int c_mkdir(void *user, const char *path)
{
    char file[600];

    (void)user;
    full(path, file, sizeof file);
    return mkdir(file, 0755) == 0 ? 0 : map_errno();
}

static int c_free(void *user, uint64_t *bytes)
{
    struct statvfs v;

    (void)user;
    if (statvfs(root, &v) != 0)
    {
        return CTL_E_CARD;
    }
    *bytes = (uint64_t)v.f_bavail * v.f_frsize;
    return 0;
}

static const char *c_held(void *user, const char *path)
{
    (void)user;
    return strcmp(path, "discs/mounted.ssd") == 0
               ? "mounted in drive 0; eject first"
               : NULL;
}

const ctl_card_ops_t ctl_host_card = {.firmware_ok = 0,
                                      .list = c_list,
                                      .stat = c_stat,
                                      .read = c_read,
                                      .write_open = c_write_open,
                                      .write = c_write,
                                      .write_close = c_write_close,
                                      .remove = c_remove,
                                      .rename = c_rename,
                                      .make_dir = c_mkdir,
                                      .free_space = c_free,
                                      .held = c_held};

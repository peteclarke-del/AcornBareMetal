#include "circle_hal.h"
#include "format.h"

#include <fatfs/ff.h>

#include <circle/alloc.h>
#include <circle/sched/scheduler.h>

#include <string.h>

/* The SD card through FatFs: long names and folders, paths relative to the
 * root of the first FAT volume with '/' between folders. */

static FATFS s_fs;
static int s_emmc_ok = 0;
static int s_mounted = 0;
static int s_mount_tried = 0;

/* One file stays open between bbc_circle_write_file calls so that reports
 * can be appended to; bbc_circle_report_finish closes it. */
static FIL s_out;
static int s_out_open = 0;
static char s_out_path[BBC_CIRCLE_PATH_MAX + 4];

extern "C" void bbc_circle_sd_ready(int emmc_ok)
{
    s_emmc_ok = emmc_ok;
}

extern "C" int bbc_circle_sd_mount(void)
{
    if (s_mounted) {
        return 1;
    }
    if (s_mount_tried || !s_emmc_ok) {
        return 0;
    }
    s_mount_tried = 1;
    if (f_mount(&s_fs, "SD:", 1) != FR_OK) {
        return 0;
    }
    s_mounted = 1;
    return 1;
}

/* "SD:/" and the path without leading slashes. */
static int volume_path(const char *path, char *out, size_t cap)
{
    size_t len;

    if (path == nullptr) {
        return -1;
    }
    while (*path == '/') {
        path++;
    }
    len = strlen(path);
    if (len > BBC_CIRCLE_PATH_MAX || len + 5u > cap) {
        return -1;
    }
    memcpy(out, "SD:/", 4u);
    memcpy(out + 4, path, len + 1u);
    return 0;
}

static int ready_path(const char *path, char *out, size_t cap)
{
    if (!bbc_circle_sd_mount()) {
        return -1;
    }
    return volume_path(path, out, cap);
}

extern "C" int bbc_circle_write_file(const char *path, const char *text,
                                     size_t len, int append)
{
    char full[BBC_CIRCLE_PATH_MAX + 8];
    UINT written = 0;

    if (ready_path(path, full, sizeof(full)) != 0) {
        return -1;
    }
    if (!append) {
        bbc_circle_report_finish();
        if (f_open(&s_out, full, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) {
            return -1;
        }
        s_out_open = 1;
        memcpy(s_out_path, full, strlen(full) + 1u);
    } else if (!s_out_open || strcmp(full, s_out_path) != 0) {
        return -1;
    }
    if (len > 0) {
        if (f_write(&s_out, text, (UINT)len, &written) != FR_OK ||
            written != (UINT)len) {
            return -1;
        }
    }
    return 0;
}

extern "C" int bbc_circle_replace_file(const char *path, const void *data,
                                       size_t len)
{
    char full[BBC_CIRCLE_PATH_MAX + 8];
    char temp[BBC_CIRCLE_PATH_MAX + 12];
    FIL file;
    UINT written = 0;
    FRESULT r;
    int ok;

    if (ready_path(path, full, sizeof(full)) != 0) {
        return -1;
    }
    bbc_snprintf(temp, sizeof(temp), "%s.new", full);
    if (f_open(&file, temp, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) {
        return -1;
    }
    ok = f_write(&file, data, (UINT)len, &written) == FR_OK &&
         written == (UINT)len;
    ok = f_close(&file) == FR_OK && ok;
    if (!ok) {
        (void)f_unlink(temp);
        return -1;
    }
    r = f_unlink(full);
    if (r != FR_OK && r != FR_NO_FILE) {
        (void)f_unlink(temp);
        return -1;
    }
    return f_rename(temp, full) == FR_OK ? 0 : -1;
}

#define READ_PIECE 65536u

extern "C" uint8_t *bbc_circle_read_file(const char *path, size_t *size_out)
{
    char full[BBC_CIRCLE_PATH_MAX + 8];
    FIL file;
    uint8_t *buffer;
    size_t size;
    UINT got = 0;

    if (size_out == nullptr || ready_path(path, full, sizeof(full)) != 0) {
        return nullptr;
    }
    if (f_open(&file, full, FA_READ) != FR_OK) {
        return nullptr;
    }
    size = (size_t)f_size(&file);
    buffer = (uint8_t *)malloc(size + 1u);
    if (buffer == nullptr) {
        (void)f_close(&file);
        return nullptr;
    }
    /* Read in pieces and let the other tasks run between them, so a large
     * disc image does not hold up the remote display. */
    for (size_t at = 0; at < size; at += got) {
        size_t want = size - at < READ_PIECE ? size - at : READ_PIECE;

        if (f_read(&file, buffer + at, (UINT)want, &got) != FR_OK ||
            got != want) {
            free(buffer);
            (void)f_close(&file);
            return nullptr;
        }
        if (CScheduler::IsActive()) {
            CScheduler::Get()->Yield();
        }
    }
    (void)f_close(&file);
    buffer[size] = 0;
    *size_out = size;
    return buffer;
}

struct bbc_circle_file {
    FIL fil;
    uint64_t size;
    DWORD *map; /* fragment table for fast seeks */
};

/* Build the fragment table of an open file. A file in a few fragments needs
 * a few entries; without a table seeks still work, by the FAT. */
static void build_map(bbc_circle_file_t *file)
{
    DWORD entries = 32;

    for (int attempt = 0; attempt < 2; attempt++) {
        FRESULT r;

        file->map = (DWORD *)malloc(entries * sizeof(DWORD));
        if (file->map == nullptr) {
            return;
        }
        file->map[0] = entries;
        file->fil.cltbl = file->map;
        r = f_lseek(&file->fil, CREATE_LINKMAP);
        if (r == FR_OK) {
            return;
        }
        file->fil.cltbl = nullptr;
        entries = file->map[0];
        free(file->map);
        file->map = nullptr;
        if (r != FR_NOT_ENOUGH_CORE) {
            return;
        }
    }
}

extern "C" bbc_circle_file_t *bbc_circle_file_open(const char *path,
                                                   uint64_t *size,
                                                   int write)
{
    char full[BBC_CIRCLE_PATH_MAX + 8];
    bbc_circle_file_t *file;

    if (size == nullptr || ready_path(path, full, sizeof(full)) != 0) {
        return nullptr;
    }
    file = (bbc_circle_file_t *)malloc(sizeof(*file));
    if (file == nullptr) {
        return nullptr;
    }
    file->map = nullptr;
    if (f_open(&file->fil, full, write ? FA_READ | FA_WRITE : FA_READ) !=
        FR_OK) {
        free(file);
        return nullptr;
    }
    file->size = f_size(&file->fil);
    build_map(file);
    *size = file->size;
    return file;
}

extern "C" int bbc_circle_file_read(bbc_circle_file_t *file, uint64_t offset,
                                    void *buf, size_t len)
{
    UINT got = 0;

    if (file == nullptr || offset > file->size || len > file->size - offset ||
        f_lseek(&file->fil, (FSIZE_t)offset) != FR_OK) {
        return -1;
    }
    return f_read(&file->fil, buf, (UINT)len, &got) == FR_OK &&
                   got == (UINT)len
               ? 0
               : -1;
}

extern "C" int bbc_circle_file_write(bbc_circle_file_t *file, uint64_t offset,
                                     const void *buf, size_t len)
{
    UINT put = 0;

    if (file == nullptr || offset > file->size || len > file->size - offset ||
        f_lseek(&file->fil, (FSIZE_t)offset) != FR_OK) {
        return -1;
    }
    return f_write(&file->fil, buf, (UINT)len, &put) == FR_OK &&
                   put == (UINT)len
               ? 0
               : -1;
}

extern "C" int bbc_circle_file_sync(bbc_circle_file_t *file)
{
    return file != nullptr && f_sync(&file->fil) == FR_OK ? 0 : -1;
}

extern "C" void bbc_circle_file_close(bbc_circle_file_t *file)
{
    if (file != nullptr) {
        (void)f_close(&file->fil);
        free(file->map);
        free(file);
    }
}

extern "C" int bbc_circle_list_dir(const char *path, bbc_circle_dir_fn fn,
                                   void *context)
{
    char full[BBC_CIRCLE_PATH_MAX + 8];
    DIR dir;
    FILINFO info;
    int count = 0;

    if (fn == nullptr || ready_path(path, full, sizeof(full)) != 0) {
        return -1;
    }
    if (f_opendir(&dir, full) != FR_OK) {
        return -1;
    }
    while (f_readdir(&dir, &info) == FR_OK && info.fname[0] != '\0') {
        if ((info.fattrib & (AM_HID | AM_SYS)) != 0) {
            continue;
        }
        fn(context, info.fname, (info.fattrib & AM_DIR) != 0,
           (uint32_t)info.fsize);
        count++;
    }
    (void)f_closedir(&dir);
    return count;
}

extern "C" int bbc_circle_make_dir(const char *path)
{
    char full[BBC_CIRCLE_PATH_MAX + 8];
    FRESULT r;

    if (ready_path(path, full, sizeof(full)) != 0) {
        return -1;
    }
    r = f_mkdir(full);
    if (r == FR_EXIST) {
        FILINFO info;

        return f_stat(full, &info) == FR_OK && (info.fattrib & AM_DIR) != 0
                   ? 0
                   : -1;
    }
    return r == FR_OK ? 0 : -1;
}

extern "C" int bbc_circle_delete_file(const char *path)
{
    char full[BBC_CIRCLE_PATH_MAX + 8];

    if (ready_path(path, full, sizeof(full)) != 0) {
        return -1;
    }
    return f_unlink(full) == FR_OK ? 0 : -1;
}

extern "C" int bbc_circle_stat(const char *path, uint64_t *size, int *is_dir)
{
    char full[BBC_CIRCLE_PATH_MAX + 8];
    FILINFO info;

    if (*path == '\0') {
        *size = 0;
        *is_dir = 1;
        return bbc_circle_sd_mount() ? 0 : -1;
    }
    if (ready_path(path, full, sizeof(full)) != 0 ||
        f_stat(full, &info) != FR_OK) {
        return -1;
    }
    *size = info.fsize;
    *is_dir = (info.fattrib & AM_DIR) != 0;
    return 0;
}

extern "C" int bbc_circle_rename(const char *from, const char *to)
{
    char a[BBC_CIRCLE_PATH_MAX + 8];
    char b[BBC_CIRCLE_PATH_MAX + 8];

    if (ready_path(from, a, sizeof(a)) != 0 ||
        volume_path(to, b, sizeof(b)) != 0) {
        return -1;
    }
    return f_rename(a, b) == FR_OK ? 0 : -1;
}

extern "C" int bbc_circle_free_space(uint64_t *bytes)
{
    DWORD clusters = 0;
    FATFS *fs = nullptr;

    if (!bbc_circle_sd_mount() || f_getfree("SD:", &clusters, &fs) != FR_OK) {
        return -1;
    }
    *bytes = (uint64_t)clusters * fs->csize * 512u;
    return 0;
}

extern "C" int bbc_circle_read_at(const char *path, uint64_t offset, void *buf,
                                  size_t len)
{
    char full[BBC_CIRCLE_PATH_MAX + 8];
    FIL file;
    UINT got = 0;
    int ok;

    if (ready_path(path, full, sizeof(full)) != 0 ||
        f_open(&file, full, FA_READ) != FR_OK) {
        return -1;
    }
    ok = f_lseek(&file, (FSIZE_t)offset) == FR_OK &&
         f_read(&file, buf, (UINT)len, &got) == FR_OK;
    (void)f_close(&file);
    return ok ? (int)got : -1;
}

static FIL s_wr;
static int s_wr_open;
static char s_wr_temp[BBC_CIRCLE_PATH_MAX + 12];
static char s_wr_final[BBC_CIRCLE_PATH_MAX + 8];

extern "C" int bbc_circle_wopen(const char *path)
{
    if (s_wr_open || ready_path(path, s_wr_final, sizeof(s_wr_final)) != 0) {
        return -1;
    }
    bbc_snprintf(s_wr_temp, sizeof(s_wr_temp), "%s.part", s_wr_final);
    if (f_open(&s_wr, s_wr_temp, FA_CREATE_ALWAYS | FA_WRITE) != FR_OK) {
        return -1;
    }
    s_wr_open = 1;
    return 0;
}

extern "C" int bbc_circle_wwrite(const void *data, size_t len)
{
    UINT put = 0;

    return s_wr_open && f_write(&s_wr, data, (UINT)len, &put) == FR_OK &&
                   put == (UINT)len
               ? 0
               : -1;
}

extern "C" int bbc_circle_wclose(int commit)
{
    FRESULT r;
    int ok;

    if (!s_wr_open) {
        return 0;
    }
    s_wr_open = 0;
    ok = f_close(&s_wr) == FR_OK;
    if (!commit || !ok) {
        (void)f_unlink(s_wr_temp);
        return ok ? 0 : -1;
    }
    r = f_unlink(s_wr_final);
    if (r != FR_OK && r != FR_NO_FILE) {
        (void)f_unlink(s_wr_temp);
        return -1;
    }
    return f_rename(s_wr_temp, s_wr_final) == FR_OK ? 0 : -1;
}

extern "C" void bbc_circle_report_finish(void)
{
    if (s_out_open) {
        (void)f_close(&s_out);
        s_out_open = 0;
    }
}

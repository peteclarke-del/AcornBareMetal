#include "circle_hal.h"
#include "format.h"

#include <fatfs/ff.h>

#include <circle/alloc.h>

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
    if (buffer == nullptr ||
        f_read(&file, buffer, (UINT)size, &got) != FR_OK || got != size) {
        free(buffer);
        (void)f_close(&file);
        return nullptr;
    }
    (void)f_close(&file);
    buffer[size] = 0;
    *size_out = size;
    return buffer;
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

extern "C" void bbc_circle_report_finish(void)
{
    if (s_out_open) {
        (void)f_close(&s_out);
        s_out_open = 0;
    }
}

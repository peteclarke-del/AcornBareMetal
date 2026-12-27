#include "ctl_path.h"

#include <string.h>

#include "ctl_proto.h"

static int lower(int c)
{
    return c >= 'A' && c <= 'Z' ? c + 32 : c;
}

const char *ctl_path_listing_name(const char *name, const char *alias)
{
    if (strlen(name) <= 63 && name[0] != '\0')
        return name;
    return alias != NULL && alias[0] != '\0' ? alias : name;
}

void ctl_path_fold(const char *path, char *out, size_t cap)
{
    size_t i = 0;

    for (; path[i] != '\0' && i + 1 < cap; i++)
    {
        out[i] = (char)lower((unsigned char)path[i]);
    }
    if (cap > 0)
    {
        out[i] = '\0';
    }
}

static int ends_with(const char *s, const char *tail)
{
    size_t n = strlen(s);
    size_t t = strlen(tail);

    return n >= t && memcmp(s + n - t, tail, t) == 0;
}

int ctl_path_check(const char *path, int allow_root)
{
    size_t len = strlen(path);
    size_t start = 0;

    if (len == 0)
    {
        return allow_root ? 0 : CTL_E_REFUSED;
    }
    if (len > CTL_PATH_MAX || path[0] == '/' || path[1] == ':')
    {
        return CTL_E_REFUSED;
    }
    for (size_t i = 0; i <= len; i++)
    {
        unsigned char c = (unsigned char)path[i];

        if (i < len && (c < 0x20 || c == 0x7F || c == '\\' || c == ':' ||
                        c == '~' || c == '*' || c == '?' || c == '"' ||
                        c == '<' || c == '>' || c == '|'))
        {
            return CTL_E_REFUSED;
        }
        if (i == len || c == '/')
        {
            size_t n = i - start;
            const char *part = path + start;

            if (n == 0 || n > 63 || (n == 1 && part[0] == '.') ||
                (n == 2 && part[0] == '.' && part[1] == '.') ||
                part[n - 1] == '.' || part[n - 1] == ' ')
            {
                return CTL_E_REFUSED;
            }
            start = i + 1;
        }
    }
    {
        char folded[CTL_PATH_MAX + 1];

        ctl_path_fold(path, folded, sizeof folded);
        if (ends_with(folded, ".part") || ends_with(folded, CTL_PUT_OLD_SUFFIX) ||
            ends_with(folded, CTL_PUT_NEW_SUFFIX))
        {
            return CTL_E_REFUSED;
        }
    }
    return 0;
}

ctl_path_class_t ctl_path_class(const char *path)
{
    char f[CTL_PATH_MAX + 1];
    const char *slash;

    ctl_path_fold(path, f, sizeof f);
    if (strcmp(f, "config/wpa_supplicant.conf") == 0)
    {
        return CTL_PATH_WIFI;
    }
    if (strcmp(f, "config/acorn.ini") == 0)
    {
        return CTL_PATH_CONFIG;
    }
    if (strncmp(f, "overlays", 8) == 0 && (f[8] == '\0' || f[8] == '/'))
    {
        return CTL_PATH_FIRMWARE;
    }
    if (strncmp(f, "firmware", 8) == 0 && (f[8] == '\0' || f[8] == '/'))
    {
        return CTL_PATH_FIRMWARE;
    }
    slash = strchr(f, '/');
    if (slash == NULL)
    {
        if (strncmp(f, "armstub", 7) == 0 || strcmp(f, "config.txt") == 0 ||
            strcmp(f, "cmdline.txt") == 0 || ends_with(f, ".img") ||
            ends_with(f, ".bin") || ends_with(f, ".elf") ||
            ends_with(f, ".dat") || ends_with(f, ".dtb"))
        {
            return CTL_PATH_FIRMWARE;
        }
    }
    return CTL_PATH_PLAIN;
}

/* Files that hold secrets, and the folder that contains them. */
int ctl_path_protected(const char *path)
{
    char f[CTL_PATH_MAX + 1];
    ctl_path_class_t c = ctl_path_class(path);

    if (c == CTL_PATH_WIFI || c == CTL_PATH_CONFIG)
    {
        return 1;
    }
    ctl_path_fold(path, f, sizeof f);
    return strcmp(f, "config") == 0;
}

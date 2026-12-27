#ifndef CTL_PATH_H
#define CTL_PATH_H

/* Which card paths a control client may name, and which of them are guarded.
 * Paths are relative to the card root and use '/'. */

#include <stddef.h>

#define CTL_PATH_MAX 200

typedef enum
{
    CTL_PATH_PLAIN,
    CTL_PATH_WIFI,     /* config/wpa_supplicant.conf: holds the passphrase */
    CTL_PATH_CONFIG,   /* config/acorn.ini */
    CTL_PATH_FIRMWARE  /* boot files: a bad write stops the Pi booting */
} ctl_path_class_t;

/* 0 when the path stays inside the card, else CTL_E_REFUSED. Refuses a
 * leading '/', a drive letter, backslash, control characters, empty, "." or
 * ".." components, a trailing dot or space, '~' (an 8.3 alias could dodge the
 * checks below), names over 63 bytes, and the ".part", ".putold" and ".putnew" suffixes. An empty path
 * is the card root and is accepted when allow_root is set. */
/* Name a put gives the file it replaces until the new one is in place. */
#define CTL_PUT_OLD_SUFFIX ".putold"
/* Name a whole-file replace writes the new contents under. */
#define CTL_PUT_NEW_SUFFIX ".putnew"

int ctl_path_check(const char *path, int allow_root);

ctl_path_class_t ctl_path_class(const char *path);
int ctl_path_protected(const char *path);

/* The path with letters folded to lower case, for comparing with names the
 * machine holds. */
void ctl_path_fold(const char *path, char *out, size_t cap);

/* The name a listing shows: a long name that does not fit a directory entry
 * (over 63 bytes) is shown by its short alias, so the entry is not hidden.
 * The alias cannot be used in a path (it has a '~'). */
const char *ctl_path_listing_name(const char *name, const char *alias);

#endif

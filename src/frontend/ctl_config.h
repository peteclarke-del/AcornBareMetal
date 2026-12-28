#ifndef CTL_CONFIG_H
#define CTL_CONFIG_H

/* Settings over the control port: the acorn.ini keys a test may read and
 * write, checked by the parser the menu loads with. A key is KEY for the
 * global settings, or MODEL.KEY for one machine's section (modelb.tube,
 * master128.slot4). Passwords, the control port and the network are not
 * offered. */

#include <stddef.h>

#include "bbc_config.h"
#include "bbc_menu.h"

/* Writes the value of key as text (empty when the file would not hold it).
 * Returns 0, or -1 for a key that is not offered. */
int ctl_config_get(const bbc_config_t *config, const char *key, char *out,
                   size_t cap);

/* Parses key = value into config as the menu's loader would. On success
 * *action is what the menu does for the key (BBC_MENU_NONE for a change that
 * waits for Apply) and *drive the disc drive it names. Returns 0, -1 for a
 * key that is not offered, -2 for a value the parser refuses. When the value
 * cannot be fitted with what the machine has, why holds the reason in
 * words; else it is empty. */
int ctl_config_set(bbc_config_t *config, const char *key, const char *value,
                   bbc_menu_action_t *action, int *drive, char *why,
                   size_t size);

/* Empties every path in config that names a protected file or folder (the
 * settings, the Wi-Fi key), as a file edited by a put may. Returns how many
 * it cleared. */
int ctl_config_scrub(bbc_config_t *config);

/* Calls emit for every key offered that the file holds, with its value. */
typedef void (*ctl_config_emit_fn)(void *context, const char *key,
                                   const char *value);
void ctl_config_list(const bbc_config_t *config, ctl_config_emit_fn emit,
                     void *context);

/* The control port's config set and config apply keep their change in the
 * menu's edit copy, staged, so the menu's Save writes what config list
 * reports until Apply or Discard. scratch is room for a copy of the settings.
 * Return values are as for ctl_config_set and ctl_config_scrub; the copy is
 * staged only when set succeeded or scrub cleared something. */
static inline int ctl_config_stage_set(bbc_menu_t *menu, bbc_config_t *scratch,
                                       const char *key, const char *value,
                                       bbc_menu_action_t *action, int *drive,
                                       char *why, size_t size)
{
    int r;

    *scratch = *bbc_menu_config(menu);
    r = ctl_config_set(scratch, key, value, action, drive, why, size);
    if (r == 0)
    {
        bbc_menu_stage(menu, scratch);
    }
    return r;
}

static inline int ctl_config_stage_scrub(bbc_menu_t *menu, bbc_config_t *scratch)
{
    int cleared;

    *scratch = *bbc_menu_config(menu);
    cleared = ctl_config_scrub(scratch);
    if (cleared != 0)
    {
        bbc_menu_stage(menu, scratch);
    }
    return cleared;
}

#endif

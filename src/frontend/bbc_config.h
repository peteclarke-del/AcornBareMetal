#ifndef BBC_CONFIG_H
#define BBC_CONFIG_H

/* The machine as hardware, saved on the SD card as /config/acorn.ini:
 *
 *   machine = modelb
 *   drive0 = discs/welcome.ssd
 *   drive0_protect = 1
 *
 *   [modelb]
 *   system_rom = OS12.ROM
 *   font_rom = SAA5050.ROM
 *   slot15 = BASIC2.ROM
 *   slot4 = ram
 *
 * Each model keeps its own ROM set, so switching machine and back loses
 * nothing. The disc drives belong to the whole configuration. Paths are
 * relative to the root of the card. Lines starting '#' or ';' are
 * comments. */

#include <stddef.h>
#include <stdint.h>

#include "bbc_machine.h"

#define BBC_CONFIG_FILE "config/acorn.ini"
#define BBC_CONFIG_PATH_MAX 256
#define BBC_CONFIG_MODELS 2
#define BBC_CONFIG_DRIVES 2

typedef enum
{
    BBC_SLOT_EMPTY = 0,
    BBC_SLOT_ROM,
    BBC_SLOT_RAM
} bbc_slot_kind_t;

typedef struct
{
    bbc_slot_kind_t kind;
    char path[BBC_CONFIG_PATH_MAX];
} bbc_config_slot_t;

typedef struct
{
    char system_rom[BBC_CONFIG_PATH_MAX];
    char font_rom[BBC_CONFIG_PATH_MAX];
    bbc_config_slot_t slot[BBC_MACHINE_SLOT_COUNT];
} bbc_config_model_t;

typedef struct
{
    char path[BBC_CONFIG_PATH_MAX];
    int write_protect;
} bbc_config_drive_t;

typedef struct
{
    bbc_model_t machine;
    bbc_config_model_t model[BBC_CONFIG_MODELS];
    bbc_config_drive_t drive[BBC_CONFIG_DRIVES];
} bbc_config_t;

/* A Model B with MOS 1.20, BASIC 2 and DFS, and a Master 128 with MOS 3.20
 * and sideways RAM in slots 4 to 7, both reading their ROMs from the root
 * of the card. The Model B is selected. */
void bbc_config_defaults(bbc_config_t *config);

/* Read settings over the current ones. Returns the number of lines not
 * understood. */
int bbc_config_parse(bbc_config_t *config, const char *text, size_t len);

/* Write the configuration as text. Returns its length, or -1 if it does not
 * fit in cap bytes with a NUL. */
int bbc_config_format(const bbc_config_t *config, char *out, size_t cap);

/* "modelb" or "master128", the names the scenarios use. */
const char *bbc_config_model_id(bbc_model_t model);
/* "BBC Model B" or "BBC Master 128". */
const char *bbc_config_model_title(bbc_model_t model);
int bbc_config_model_from_id(const char *id, bbc_model_t *model);
/* What the model itself puts in a slot the configuration leaves empty: the
 * Master 128 has sideways RAM in slots 4 to 7 and its system ROM fills 9
 * to 15. NULL when the slot is truly empty. */
const char *bbc_config_slot_builtin(bbc_model_t model, int slot);

/* Sector image layout and sides from a file name: .ssd and .dsd are DFS,
 * .adf, .adm and .adl ADFS, and .dsd and .adl have two sides. Returns -1
 * for other names. */
int bbc_config_disc_kind(const char *name, bbc_disc_layout_t *layout,
                         int *sides);
/* Bytes in a whole 80-track image of that kind. */
size_t bbc_config_disc_size(bbc_disc_layout_t layout, int sides);

/* File access for bbc_config_build. read returns a malloc() buffer. */
typedef struct
{
    void *context;
    uint8_t *(*read)(void *context, const char *path, size_t *size);
    void (*note)(void *context, const char *text);
} bbc_config_io_t;

/* Set up a newly created machine from the selected model's ROMs, noting
 * each ROM that will not load. Discs are left to the caller. Returns -1 if
 * the system ROM is missing or unusable, so the machine cannot start. */
int bbc_config_build(const bbc_config_t *config, bbc_machine_t *machine,
                     const bbc_config_io_t *io);

#endif

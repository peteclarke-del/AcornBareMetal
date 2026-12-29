#ifndef BBC_SCENARIO_H
#define BBC_SCENARIO_H

#include <stddef.h>

#define BBC_SCENARIO_ID_MAX 96
#define BBC_SCENARIO_TAGS_MAX 128
#define BBC_SCENARIO_MODEL_MAX 24
#define BBC_SCENARIO_RUN_IN_MAX 16
#define BBC_SCENARIO_GAP_MAX 160
#define BBC_SCENARIO_PROFILE_MAX 256
#define BBC_SCENARIO_GOLDEN_MAX 256
#define BBC_SCENARIO_ASSET_NAME_MAX 64
#define BBC_SCENARIO_MAX_REQUIRES 16
#define BBC_SCENARIO_MAX_STEPS 96
#define BBC_SCENARIO_STEP_COMMAND_MAX 32
#define BBC_SCENARIO_STEP_ARG_MAX 384
#define BBC_SCENARIO_STEP_TEXT_MAX 192
#define BBC_SCENARIO_STEP_NAME_MAX 64
#define BBC_SCENARIO_STEP_OPTION_MAX 64
#define BBC_SCENARIO_LINE_MAX 512

typedef enum {
    BBC_SCENARIO_STEP_INVALID = 0,
    BBC_SCENARIO_STEP_RESET,
    BBC_SCENARIO_STEP_BOOT,
    BBC_SCENARIO_STEP_BOOT_REFUSED,
    BBC_SCENARIO_STEP_RUN_FIELDS,
    BBC_SCENARIO_STEP_RUN_FIELDS_DRAWN,
    BBC_SCENARIO_STEP_RUN_UNTIL_TEXT,
    BBC_SCENARIO_STEP_PRESS,
    BBC_SCENARIO_STEP_RELEASE,
    BBC_SCENARIO_STEP_TYPE,
    BBC_SCENARIO_STEP_MOUSE_MOVE,
    BBC_SCENARIO_STEP_MOUSE_BUTTON,
    BBC_SCENARIO_STEP_INSERT_FLOPPY,
    BBC_SCENARIO_STEP_REPLACE_FLOPPY,
    BBC_SCENARIO_STEP_INSERT_HDD,
    BBC_SCENARIO_STEP_REPLACE_HDD,
    BBC_SCENARIO_STEP_INSERT_TAPE,
    BBC_SCENARIO_STEP_EJECT_TAPE,
    BBC_SCENARIO_STEP_CAPTURE_TAPE,
    BBC_SCENARIO_STEP_CAPTURE_UEF,
    BBC_SCENARIO_STEP_REPLAY_TAPE,
    BBC_SCENARIO_STEP_SERIAL_RX,
    BBC_SCENARIO_STEP_SERIAL_LINE,
    BBC_SCENARIO_STEP_PRINTER_ACK,
    BBC_SCENARIO_STEP_STICK,
    BBC_SCENARIO_STEP_VIA_PIN,
    BBC_SCENARIO_STEP_INSERT_CARTRIDGE,
    BBC_SCENARIO_STEP_EJECT_CARTRIDGE,
    BBC_SCENARIO_STEP_CARTRIDGE_MODE,
    BBC_SCENARIO_STEP_INSERT_MMC,
    BBC_SCENARIO_STEP_REPLACE_MMC,
    BBC_SCENARIO_STEP_EJECT_MMC,
    BBC_SCENARIO_STEP_EXPECT_TEXT,
    BBC_SCENARIO_STEP_EXPECT_FRAME,
    BBC_SCENARIO_STEP_PROBE,
    BBC_SCENARIO_STEP_EXPECT_MEM,
    BBC_SCENARIO_STEP_EXPECT_SERIAL_TX,
    BBC_SCENARIO_STEP_EXPECT_CASSETTE_MOTOR,
    BBC_SCENARIO_STEP_EXPECT_PRINTER,
    BBC_SCENARIO_STEP_EXPECT_PRINTER_STROBES,
    BBC_SCENARIO_STEP_EXPECT_AUDIO,
    BBC_SCENARIO_STEP_EXPECT_METRIC,
    BBC_SCENARIO_STEP_CAPTURE,
    BBC_SCENARIO_STEP_ASSET_HASH
} bbc_scenario_step_kind_t;

typedef struct {
    bbc_scenario_step_kind_t kind;
    char command[BBC_SCENARIO_STEP_COMMAND_MAX];
    char arg[BBC_SCENARIO_STEP_ARG_MAX];
    char text[BBC_SCENARIO_STEP_TEXT_MAX];
    int has_text;
    char name[BBC_SCENARIO_STEP_NAME_MAX];
    char option[BBC_SCENARIO_STEP_OPTION_MAX];
    unsigned count;
    unsigned count2;
    int has_count;
    long value1;
    long value2;
    int has_value1;
    int has_value2;
} bbc_scenario_step_t;

typedef struct {
    char id[BBC_SCENARIO_ID_MAX];
    char tags[BBC_SCENARIO_TAGS_MAX];
    char model[BBC_SCENARIO_MODEL_MAX];
    char requires[BBC_SCENARIO_MAX_REQUIRES][BBC_SCENARIO_ASSET_NAME_MAX];
    size_t require_count;
    unsigned timeout_fields;
    int has_timeout_fields;
    int has_profile;
    char profile[BBC_SCENARIO_PROFILE_MAX];
    int has_golden;
    char golden[BBC_SCENARIO_GOLDEN_MAX];
    char run_in[BBC_SCENARIO_RUN_IN_MAX];
    /* A fault the scenario is known to hit: a failure reports NOT RUN with
     * this text, a pass fails so the header gets removed. Empty if none. */
    char known_gap[BBC_SCENARIO_GAP_MAX];
    bbc_scenario_step_t steps[BBC_SCENARIO_MAX_STEPS];
    size_t step_count;
    int has_steps;
} bbc_scenario_t;

/* Parse one scenario from a text buffer. Returns 0 on success and -1 on
 * error. On error, err (when not NULL) holds a short diagnostic with the
 * line number. */
int bbc_scenario_parse(const char *text, size_t len, bbc_scenario_t *out,
                       char *err, size_t errcap);

/* Read and parse a scenario file. Uses stdio and is built only into the host
 * runner; the shared parser above stays freestanding. */
int bbc_scenario_load_file(const char *path, bbc_scenario_t *out, char *err,
                           size_t errcap);

#endif

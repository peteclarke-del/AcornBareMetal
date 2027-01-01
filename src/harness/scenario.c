#include "scenario.h"
#include "format.h"
#include "platform.h"

#include <stdlib.h>
#include <string.h>

static void scenario_error(char *err, size_t cap, unsigned line,
                           const char *message)
{
    if (err != NULL && cap > 0) {
        if (line > 0) {
            (void)bbc_snprintf(err, cap, "line %u: %s", line, message);
        } else {
            (void)bbc_snprintf(err, cap, "%s", message);
        }
    }
}

static void error_text(char *err, size_t cap, unsigned line, const char *what,
                       const char *message)
{
    char text[160];

    (void)bbc_snprintf(text, sizeof(text), "%s: %s", message, what);
    scenario_error(err, cap, line, text);
}

static int is_space(char ch)
{
    return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n';
}

static int is_alpha(char ch)
{
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
}

static int is_digit(char ch)
{
    return ch >= '0' && ch <= '9';
}

static char *trim(char *text)
{
    char *end;

    while (*text != '\0' && is_space(*text)) {
        text++;
    }
    end = text;
    while (*end != '\0') {
        end++;
    }
    while (end > text && is_space(end[-1])) {
        end--;
    }
    *end = '\0';
    return text;
}

static void normalize_lower(char *text)
{
    for (size_t i = 0; text[i] != '\0'; i++) {
        if (text[i] >= 'A' && text[i] <= 'Z') {
            text[i] = (char)(text[i] - 'A' + 'a');
        }
    }
}

static int valid_name(const char *name, int allow_dash)
{
    size_t i = 0;

    if (name[0] == '\0') {
        return 0;
    }
    if (!(is_alpha(name[0]) || (allow_dash && name[0] == '-'))) {
        return 0;
    }
    while (name[i] != '\0') {
        char ch = name[i];
        if (!(is_alpha(ch) || is_digit(ch) || ch == '_' ||
              (allow_dash && ch == '-'))) {
            return 0;
        }
        i++;
    }
    return 1;
}

static int valid_scenario_id(const char *id)
{
    size_t i = 0;

    if (id[0] == '\0' || !is_alpha(id[0])) {
        return 0;
    }
    while (id[i] != '\0') {
        char ch = id[i];
        if (!(is_alpha(ch) || is_digit(ch) || ch == '_' || ch == '.' ||
              ch == '-')) {
            return 0;
        }
        i++;
    }
    return 1;
}

static int valid_model(const char *model)
{
    static const char *const models[] = {
        "master128", "master128_turbo", "master512", "master512_1mb", "aiv",
        "modelb", "bplus", "electron"
    };

    for (size_t i = 0; i < sizeof(models) / sizeof(models[0]); i++) {
        if (strcmp(model, models[i]) == 0) {
            return 1;
        }
    }
    return 0;
}

static int valid_run_in(const char *run_in)
{
    return strcmp(run_in, "host") == 0 || strcmp(run_in, "pi") == 0 ||
           strcmp(run_in, "both") == 0;
}

static int copy_field(char *dst, size_t cap, const char *src, unsigned line,
                      const char *name, char *err, size_t errcap)
{
    size_t len = strlen(src);

    if (len >= cap) {
        char message[96];
        (void)bbc_snprintf(message, sizeof(message), "%s is too long", name);
        scenario_error(err, errcap, line, message);
        return -1;
    }
    memcpy(dst, src, len + 1u);
    return 0;
}

/* Parse one quoted string. *cursor must point at the opening quote. On
 * success, the cursor moves past the closing quote. */
static int parse_quoted(const char **cursor, char *out, size_t cap, int store,
                        unsigned line, char *err, size_t errcap)
{
    const char *p = *cursor;
    size_t used = 0;

    if (*p != '"') {
        scenario_error(err, errcap, line, "expected quoted string");
        return -1;
    }
    p++;
    for (;;) {
        char ch = *p;
        if (ch == '\0') {
            scenario_error(err, errcap, line, "unterminated quoted string");
            return -1;
        }
        p++;
        if (ch == '"') {
            break;
        }
        if (ch == '\\') {
            char esc = *p;
            if (esc == '\0') {
                scenario_error(err, errcap, line,
                               "unterminated quoted string");
                return -1;
            }
            p++;
            switch (esc) {
            case '"':
                ch = '"';
                break;
            case '\\':
                ch = '\\';
                break;
            case 'r':
                ch = '\r';
                break;
            case 'n':
                ch = '\n';
                break;
            default:
                scenario_error(err, errcap, line,
                               "unsupported escape in quoted string");
                return -1;
            }
        }
        if (store) {
            if (used + 1u >= cap) {
                scenario_error(err, errcap, line,
                               "quoted string is too long");
                return -1;
            }
            out[used++] = ch;
        }
    }
    if (store && cap > 0) {
        out[used] = '\0';
    }
    *cursor = p;
    return 0;
}

static void skip_spaces(char **cursor)
{
    while (**cursor != '\0' && is_space(**cursor)) {
        (*cursor)++;
    }
}

static int take_word(char **cursor, char *out, size_t cap, const char *what,
                     unsigned line, char *err, size_t errcap)
{
    char *p = *cursor;
    char *start;
    size_t len;

    skip_spaces(&p);
    if (*p == '\0' || *p == '"') {
        error_text(err, errcap, line, what, "missing argument");
        return -1;
    }
    start = p;
    while (*p != '\0' && !is_space(*p)) {
        p++;
    }
    len = (size_t)(p - start);
    if (len >= cap) {
        error_text(err, errcap, line, what, "argument is too long");
        return -1;
    }
    memcpy(out, start, len);
    out[len] = '\0';
    *cursor = p;
    return 0;
}

static int require_end(char *cursor, unsigned line, char *err, size_t errcap)
{
    skip_spaces(&cursor);
    if (*cursor != '\0') {
        scenario_error(err, errcap, line, "unexpected trailing argument");
        return -1;
    }
    return 0;
}

static int parse_uint_token(const char *text, unsigned max, unsigned *out)
{
    unsigned long long value = 0;

    if (*text == '\0') {
        return -1;
    }
    for (size_t i = 0; text[i] != '\0'; i++) {
        unsigned digit;
        if (!is_digit(text[i])) {
            return -1;
        }
        digit = (unsigned)(text[i] - '0');
        value = value * 10ull + digit;
        if (value > max) {
            return -1;
        }
    }
    *out = (unsigned)value;
    return 0;
}

static int take_uint(char **cursor, unsigned max, unsigned *out,
                     const char *what, unsigned line, char *err, size_t errcap)
{
    char token[32];

    if (take_word(cursor, token, sizeof(token), what, line, err, errcap) !=
        0) {
        return -1;
    }
    if (parse_uint_token(token, max, out) != 0) {
        error_text(err, errcap, line, what, "invalid unsigned integer");
        return -1;
    }
    return 0;
}

static int parse_signed_token(const char *text, long *out)
{
    long long value = 0;
    int negative = 0;
    size_t i = 0;
    unsigned long long limit = 2147483647ull;

    if (text[i] == '-') {
        negative = 1;
        limit = 2147483648ull;
        i++;
    } else if (text[i] == '+') {
        i++;
    }
    if (text[i] == '\0') {
        return -1;
    }
    for (; text[i] != '\0'; i++) {
        unsigned digit;
        if (!is_digit(text[i])) {
            return -1;
        }
        digit = (unsigned)(text[i] - '0');
        value = value * 10 + digit;
        if (value > (long long)limit) {
            return -1;
        }
    }
    *out = negative ? (long)(-value) : (long)value;
    return 0;
}

static int parse_mouse_move(char *cursor, bbc_scenario_step_t *step,
                            unsigned line, char *err, size_t errcap)
{
    char token[48];
    char *comma;
    long dx;
    long dy;

    if (take_word(&cursor, token, sizeof(token), "mouse_move", line, err,
                  errcap) != 0) {
        return -1;
    }
    comma = strchr(token, ',');
    if (comma == NULL || strchr(comma + 1, ',') != NULL) {
        scenario_error(err, errcap, line,
                       "mouse_move needs DX,DY without spaces");
        return -1;
    }
    *comma = '\0';
    if (parse_signed_token(token, &dx) != 0 ||
        parse_signed_token(comma + 1, &dy) != 0) {
        scenario_error(err, errcap, line,
                       "mouse_move needs signed integer DX,DY");
        return -1;
    }
    if (require_end(cursor, line, err, errcap) != 0) {
        return -1;
    }
    step->value1 = dx;
    step->value2 = dy;
    step->has_value1 = 1;
    step->has_value2 = 1;
    return 0;
}

static int parse_text_only(char *arg, unsigned line, bbc_scenario_step_t *step,
                           char *err, size_t errcap)
{
    const char *cursor = arg;

    if (*cursor != '"') {
        scenario_error(err, errcap, line,
                       "step needs a quoted text argument");
        return -1;
    }
    if (parse_quoted(&cursor, step->text, sizeof(step->text), 1, line, err,
                     errcap) != 0) {
        return -1;
    }
    while (*cursor != '\0' && is_space(*cursor)) {
        cursor++;
    }
    if (*cursor != '\0') {
        scenario_error(err, errcap, line,
                       "unexpected text after quoted argument");
        return -1;
    }
    step->has_text = 1;
    return 0;
}

/* Read one key=value pair from cursor. Returns 1 on a pair, 0 at the end,
 * and -1 on a syntax error. A value may be a quoted string. */
static int next_key_value(char **cursor, char *key, size_t keycap, char *value,
                          size_t valuecap, unsigned line, char *err,
                          size_t errcap)
{
    char *p = *cursor;
    char *start;
    size_t len;

    skip_spaces(&p);
    if (*p == '\0') {
        *cursor = p;
        return 0;
    }
    if (!(is_alpha(*p) || *p == '_')) {
        scenario_error(err, errcap, line, "expected key=value argument");
        return -1;
    }
    start = p;
    while (is_alpha(*p) || is_digit(*p) || *p == '_') {
        p++;
    }
    len = (size_t)(p - start);
    if (len >= keycap) {
        scenario_error(err, errcap, line, "key is too long");
        return -1;
    }
    memcpy(key, start, len);
    key[len] = '\0';
    if (*p != '=') {
        scenario_error(err, errcap, line, "expected key=value argument");
        return -1;
    }
    p++;
    if (*p == '"') {
        const char *quoted = p;
        if (parse_quoted(&quoted, value, valuecap, 1, line, err, errcap) !=
            0) {
            return -1;
        }
        p = (char *)quoted;
        if (*p != '\0' && !is_space(*p)) {
            scenario_error(err, errcap, line,
                           "unexpected text after quoted value");
            return -1;
        }
    } else {
        start = p;
        while (*p != '\0' && !is_space(*p)) {
            if (*p == '"') {
                scenario_error(err, errcap, line,
                               "unexpected quote in value");
                return -1;
            }
            p++;
        }
        len = (size_t)(p - start);
        if (len == 0) {
            scenario_error(err, errcap, line, "empty key=value argument");
            return -1;
        }
        if (len >= valuecap) {
            scenario_error(err, errcap, line, "value is too long");
            return -1;
        }
        memcpy(value, start, len);
        value[len] = '\0';
    }
    *cursor = p;
    return 1;
}

static int parse_expect_mem(char *cursor, bbc_scenario_step_t *step,
                            unsigned line, char *err, size_t errcap)
{
    int saw_addr = 0;
    int saw_bytes = 0;
    int saw_ascii = 0;

    for (;;) {
        char key[32];
        char value[BBC_SCENARIO_STEP_TEXT_MAX];
        int result = next_key_value(&cursor, key, sizeof(key), value,
                                    sizeof(value), line, err, errcap);
        if (result < 0) {
            return -1;
        }
        if (result == 0) {
            break;
        }
        if (strcmp(key, "addr") == 0) {
            if (saw_addr) {
                scenario_error(err, errcap, line,
                               "duplicate addr in expect_mem");
                return -1;
            }
            saw_addr = 1;
        } else if (strcmp(key, "bytes") == 0) {
            if (saw_bytes) {
                scenario_error(err, errcap, line,
                               "duplicate bytes in expect_mem");
                return -1;
            }
            saw_bytes = 1;
        } else if (strcmp(key, "ascii") == 0) {
            if (saw_ascii) {
                scenario_error(err, errcap, line,
                               "duplicate ascii in expect_mem");
                return -1;
            }
            saw_ascii = 1;
            if (copy_field(step->text, sizeof(step->text), value, line,
                           "ascii", err, errcap) != 0) {
                return -1;
            }
            step->has_text = 1;
        } else {
            error_text(err, errcap, line, key, "unknown expect_mem key");
            return -1;
        }
    }
    if (!saw_addr || (!saw_bytes && !saw_ascii)) {
        scenario_error(err, errcap, line,
                       "expect_mem needs addr=... and bytes=... or ascii=\"...\"");
        return -1;
    }
    if (saw_bytes && saw_ascii) {
        scenario_error(err, errcap, line,
                       "expect_mem cannot use both bytes and ascii");
        return -1;
    }
    return 0;
}

static int parse_expect_frame(char *cursor, unsigned line, char *err,
                              size_t errcap)
{
    int pairs = 0;

    for (;;) {
        char key[32];
        char value[128];
        int result = next_key_value(&cursor, key, sizeof(key), value,
                                    sizeof(value), line, err, errcap);
        if (result < 0) {
            return -1;
        }
        if (result == 0) {
            break;
        }
        if (strcmp(key, "region") != 0 && strcmp(key, "hash") != 0) {
            error_text(err, errcap, line, key, "unknown expect_frame key");
            return -1;
        }
        pairs++;
    }
    if (pairs == 0) {
        scenario_error(err, errcap, line,
                       "expect_frame needs region=... or hash=...");
        return -1;
    }
    return 0;
}

static int parse_expect_audio(char *cursor, unsigned line, char *err,
                              size_t errcap)
{
    int pairs = 0;

    for (;;) {
        char key[32];
        char value[128];
        int result = next_key_value(&cursor, key, sizeof(key), value,
                                    sizeof(value), line, err, errcap);
        if (result < 0) {
            return -1;
        }
        if (result == 0) {
            break;
        }
        if (strcmp(key, "hash") != 0 && strcmp(key, "rms") != 0 &&
            strcmp(key, "min") != 0 && strcmp(key, "max") != 0 &&
            strcmp(key, "freq") != 0) {
            error_text(err, errcap, line, key, "unknown expect_audio key");
            return -1;
        }
        if (strcmp(key, "hash") != 0 && strstr(value, "..") == NULL) {
            error_text(err, errcap, line, key,
                       "expect_audio value must be a LO..HI range");
            return -1;
        }
        pairs++;
    }
    if (pairs == 0) {
        scenario_error(err, errcap, line,
                       "expect_audio needs hash=... or rms/min/max values");
        return -1;
    }
    return 0;
}

static int parse_expect_metric(char *cursor, unsigned line, char *err,
                               size_t errcap)
{
    int pairs = 0;

    for (;;) {
        char key[32];
        char value[64];
        int result = next_key_value(&cursor, key, sizeof(key), value,
                                    sizeof(value), line, err, errcap);
        if (result < 0) {
            return -1;
        }
        if (result == 0) {
            break;
        }
        pairs++;
    }
    if (pairs == 0) {
        scenario_error(err, errcap, line,
                       "expect_metric needs at least one name=value pair");
        return -1;
    }
    return 0;
}

static int take_asset(char **cursor, char *out, unsigned line, char *err,
                      size_t errcap)
{
    if (take_word(cursor, out, BBC_SCENARIO_ASSET_NAME_MAX, "asset", line,
                  err, errcap) != 0) {
        return -1;
    }
    if (!valid_name(out, 1)) {
        scenario_error(err, errcap, line, "invalid asset name");
        return -1;
    }
    return 0;
}

static int take_named(char **cursor, char *out, const char *what,
                      unsigned line, char *err, size_t errcap)
{
    if (take_word(cursor, out, BBC_SCENARIO_STEP_NAME_MAX, what, line, err,
                  errcap) != 0) {
        return -1;
    }
    if (!valid_name(out, 1)) {
        error_text(err, errcap, line, out, "invalid name");
        return -1;
    }
    return 0;
}

static int parse_mmc_insert(char *cursor, bbc_scenario_step_t *step,
                            int replace, unsigned line, char *err,
                            size_t errcap)
{
    step->kind = replace ? BBC_SCENARIO_STEP_REPLACE_MMC
                         : BBC_SCENARIO_STEP_INSERT_MMC;
    if (take_asset(&cursor, step->name, line, err, errcap) != 0) {
        return -1;
    }
    return require_end(cursor, line, err, errcap);
}

static int parse_insert(char *cursor, bbc_scenario_step_t *step, int replace,
                        unsigned line, char *err, size_t errcap)
{
    char target[24];

    if (take_word(&cursor, target, sizeof(target), "insert target", line,
                  err, errcap) != 0) {
        return -1;
    }
    normalize_lower(target);
    if (strcmp(target, "floppy") == 0 || strcmp(target, "hdd") == 0) {
        unsigned max = strcmp(target, "floppy") == 0 ? 3u : 15u;
        if (take_uint(&cursor, max, &step->count, "drive number", line, err,
                      errcap) != 0) {
            return -1;
        }
        step->has_count = 1;
        if (take_asset(&cursor, step->name, line, err, errcap) != 0) {
            return -1;
        }
        if (strcmp(target, "floppy") == 0) {
            char *rest = cursor;

            skip_spaces(&rest);
            if (*rest != '\0') {
                char word[16];

                if (take_word(&rest, word, sizeof(word), "floppy option",
                              line, err, errcap) != 0) {
                    return -1;
                }
                normalize_lower(word);
                if (strcmp(word, "readonly") != 0) {
                    error_text(err, errcap, line, word,
                               "unknown floppy option");
                    return -1;
                }
                step->count2 = 1u;
                cursor = rest;
            }
            step->kind = replace ? BBC_SCENARIO_STEP_REPLACE_FLOPPY
                                 : BBC_SCENARIO_STEP_INSERT_FLOPPY;
        } else {
            step->kind = replace ? BBC_SCENARIO_STEP_REPLACE_HDD
                                 : BBC_SCENARIO_STEP_INSERT_HDD;
        }
    } else if (strcmp(target, "cartridge") == 0 && !replace) {
        if (take_uint(&cursor, 3u, &step->count, "cartridge socket", line,
                      err, errcap) != 0) {
            return -1;
        }
        step->has_count = 1;
        if (take_asset(&cursor, step->name, line, err, errcap) != 0) {
            return -1;
        }
        step->kind = BBC_SCENARIO_STEP_INSERT_CARTRIDGE;
    } else if (strcmp(target, "tape") == 0 && !replace) {
        if (take_asset(&cursor, step->name, line, err, errcap) != 0) {
            return -1;
        }
        step->kind = BBC_SCENARIO_STEP_INSERT_TAPE;
    } else if (strcmp(target, "mmc") == 0) {
        return parse_mmc_insert(cursor, step, replace, line, err, errcap);
    } else {
        error_text(err, errcap, line, target,
                   replace ? "unknown replace target" : "unknown insert target");
        return -1;
    }
    return require_end(cursor, line, err, errcap);
}

static int parse_eject(char *cursor, bbc_scenario_step_t *step, unsigned line,
                       char *err, size_t errcap)
{
    char target[24];

    if (take_word(&cursor, target, sizeof(target), "eject target", line, err,
                  errcap) != 0) {
        return -1;
    }
    normalize_lower(target);
    if (strcmp(target, "tape") == 0) {
        step->kind = BBC_SCENARIO_STEP_EJECT_TAPE;
    } else if (strcmp(target, "mmc") == 0) {
        step->kind = BBC_SCENARIO_STEP_EJECT_MMC;
    } else if (strcmp(target, "cartridge") == 0) {
        if (take_uint(&cursor, 3u, &step->count, "cartridge socket", line,
                      err, errcap) != 0) {
            return -1;
        }
        step->has_count = 1;
        step->kind = BBC_SCENARIO_STEP_EJECT_CARTRIDGE;
    } else {
        error_text(err, errcap, line, target, "unknown eject target");
        return -1;
    }
    return require_end(cursor, line, err, errcap);
}

static int parse_on_off(char *cursor, char *out, const char *what,
                        unsigned line, char *err, size_t errcap)
{
    if (take_word(&cursor, out, BBC_SCENARIO_STEP_OPTION_MAX, what, line, err,
                  errcap) != 0) {
        return -1;
    }
    normalize_lower(out);
    if (strcmp(out, "on") != 0 && strcmp(out, "off") != 0) {
        error_text(err, errcap, line, out, "expected on or off");
        return -1;
    }
    return require_end(cursor, line, err, errcap);
}

static int take_option(char **cursor, char *out, const char *const *options,
                       size_t option_count, const char *what, unsigned line,
                       char *err, size_t errcap)
{
    if (take_word(cursor, out, BBC_SCENARIO_STEP_OPTION_MAX, what, line, err,
                  errcap) != 0) {
        return -1;
    }
    normalize_lower(out);
    for (size_t i = 0; i < option_count; i++) {
        if (strcmp(out, options[i]) == 0) {
            return 0;
        }
    }
    error_text(err, errcap, line, out, "unsupported option");
    return -1;
}

static int parse_one_option(char *cursor, char *out,
                            const char *const *options, size_t option_count,
                            const char *what, unsigned line, char *err,
                            size_t errcap)
{
    if (take_option(&cursor, out, options, option_count, what, line, err,
                    errcap) != 0) {
        return -1;
    }
    return require_end(cursor, line, err, errcap);
}

static int parse_step_args(bbc_scenario_step_t *step, unsigned line,
                           char *err, size_t errcap)
{
    char *cursor = step->arg;
    const char *command = step->command;
    char token[BBC_SCENARIO_STEP_NAME_MAX];

    if (strcmp(command, "reset") == 0) {
        static const char *const options[] = {"cold", "break", "warm"};
        step->kind = BBC_SCENARIO_STEP_RESET;
        return parse_one_option(cursor, step->option, options,
                                sizeof(options) / sizeof(options[0]), "reset",
                                line, err, errcap);
    }
    if (strcmp(command, "boot") == 0) {
        step->kind = BBC_SCENARIO_STEP_BOOT;
        return require_end(cursor, line, err, errcap);
    }
    if (strcmp(command, "probe") == 0) {
        step->kind = BBC_SCENARIO_STEP_PROBE;
        return require_end(cursor, line, err, errcap);
    }
    if (strcmp(command, "boot_refused") == 0) {
        step->kind = BBC_SCENARIO_STEP_BOOT_REFUSED;
        return require_end(cursor, line, err, errcap);
    }
    if (strcmp(command, "run_fields") == 0) {
        step->kind = BBC_SCENARIO_STEP_RUN_FIELDS;
        if (take_uint(&cursor, 4294967295u, &step->count, "field count",
                      line, err, errcap) != 0) {
            return -1;
        }
        step->has_count = 1;
        return require_end(cursor, line, err, errcap);
    }
    if (strcmp(command, "run_fields_drawn") == 0) {
        step->kind = BBC_SCENARIO_STEP_RUN_FIELDS_DRAWN;
        if (take_uint(&cursor, 4294967295u, &step->count, "field count",
                      line, err, errcap) != 0) {
            return -1;
        }
        step->has_count = 1;
        skip_spaces(&cursor);
        if (*cursor != '\0' &&
            take_uint(&cursor, 64u, &step->count2, "text rows", line, err,
                      errcap) != 0) {
            return -1;
        }
        return require_end(cursor, line, err, errcap);
    }
    if (strcmp(command, "run_until_text") == 0) {
        step->kind = BBC_SCENARIO_STEP_RUN_UNTIL_TEXT;
        return parse_text_only(cursor, line, step, err, errcap);
    }
    if (strcmp(command, "type") == 0) {
        step->kind = BBC_SCENARIO_STEP_TYPE;
        return parse_text_only(cursor, line, step, err, errcap);
    }
    if (strcmp(command, "serial_rx") == 0) {
        step->kind = BBC_SCENARIO_STEP_SERIAL_RX;
        return parse_text_only(cursor, line, step, err, errcap);
    }
    if (strcmp(command, "expect_text") == 0) {
        step->kind = BBC_SCENARIO_STEP_EXPECT_TEXT;
        return parse_text_only(cursor, line, step, err, errcap);
    }
    if (strcmp(command, "expect_serial_tx") == 0) {
        step->kind = BBC_SCENARIO_STEP_EXPECT_SERIAL_TX;
        return parse_text_only(cursor, line, step, err, errcap);
    }
    if (strcmp(command, "expect_printer") == 0) {
        step->kind = BBC_SCENARIO_STEP_EXPECT_PRINTER;
        return parse_text_only(cursor, line, step, err, errcap);
    }
    if (strcmp(command, "press") == 0 || strcmp(command, "release") == 0) {
        step->kind = strcmp(command, "press") == 0
                         ? BBC_SCENARIO_STEP_PRESS
                         : BBC_SCENARIO_STEP_RELEASE;
        if (take_word(&cursor, step->name, sizeof(step->name), "key", line,
                      err, errcap) != 0) {
            return -1;
        }
        normalize_lower(step->name);
        for (size_t i = 0; step->name[i] != '\0'; i++) {
            char ch = step->name[i];
            if (!(is_alpha(ch) || is_digit(ch) || ch == '_' || ch == '+' ||
                  ch == '-' || ch == '.')) {
                scenario_error(err, errcap, line, "invalid key name");
                return -1;
            }
        }
        return require_end(cursor, line, err, errcap);
    }
    if (strcmp(command, "mouse_move") == 0) {
        step->kind = BBC_SCENARIO_STEP_MOUSE_MOVE;
        return parse_mouse_move(cursor, step, line, err, errcap);
    }
    if (strcmp(command, "mouse_button") == 0) {
        static const char *const actions[] = {"down", "up"};
        step->kind = BBC_SCENARIO_STEP_MOUSE_BUTTON;
        if (take_word(&cursor, token, sizeof(token), "mouse button", line,
                      err, errcap) != 0) {
            return -1;
        }
        normalize_lower(token);
        if (strcmp(token, "l") == 0) {
            strcpy(step->name, "L");
        } else if (strcmp(token, "m") == 0) {
            strcpy(step->name, "M");
        } else if (strcmp(token, "r") == 0) {
            strcpy(step->name, "R");
        } else {
            scenario_error(err, errcap, line,
                           "mouse_button needs L, M or R");
            return -1;
        }
        if (take_word(&cursor, step->option, sizeof(step->option),
                      "mouse action", line, err, errcap) != 0) {
            return -1;
        }
        normalize_lower(step->option);
        if (strcmp(step->option, actions[0]) != 0 &&
            strcmp(step->option, actions[1]) != 0) {
            scenario_error(err, errcap, line,
                           "mouse_button needs down or up");
            return -1;
        }
        return require_end(cursor, line, err, errcap);
    }
    if (strcmp(command, "insert") == 0) {
        return parse_insert(cursor, step, 0, line, err, errcap);
    }
    if (strcmp(command, "replace") == 0) {
        return parse_insert(cursor, step, 1, line, err, errcap);
    }
    if (strcmp(command, "eject") == 0) {
        return parse_eject(cursor, step, line, err, errcap);
    }
    if (strcmp(command, "capture_tape") == 0 ||
        strcmp(command, "capture_uef") == 0 ||
        strcmp(command, "replay_tape") == 0) {
        step->kind = strcmp(command, "capture_tape") == 0
                         ? BBC_SCENARIO_STEP_CAPTURE_TAPE
                     : strcmp(command, "capture_uef") == 0
                         ? BBC_SCENARIO_STEP_CAPTURE_UEF
                         : BBC_SCENARIO_STEP_REPLAY_TAPE;
        if (take_named(&cursor, step->name, "capture name", line, err,
                       errcap) != 0) {
            return -1;
        }
        return require_end(cursor, line, err, errcap);
    }
    if (strcmp(command, "capture") == 0) {
        static const char *const options[] = {
            "frame", "audio", "trace", "state"
        };
        step->kind = BBC_SCENARIO_STEP_CAPTURE;
        return parse_one_option(cursor, step->option, options,
                                sizeof(options) / sizeof(options[0]),
                                "capture kind", line, err, errcap);
    }
    if (strcmp(command, "serial_line") == 0) {
        static const char *const lines[] = {"rts", "cts", "dcd", "break"};
        static const char *const states[] = {"asserted", "clear"};
        step->kind = BBC_SCENARIO_STEP_SERIAL_LINE;
        if (take_option(&cursor, step->name, lines,
                        sizeof(lines) / sizeof(lines[0]), "serial line",
                        line, err, errcap) != 0) {
            return -1;
        }
        if (take_option(&cursor, step->option, states,
                        sizeof(states) / sizeof(states[0]), "serial state",
                        line, err, errcap) != 0) {
            return -1;
        }
        return require_end(cursor, line, err, errcap);
    }
    if (strcmp(command, "printer_ack") == 0) {
        step->kind = BBC_SCENARIO_STEP_PRINTER_ACK;
        return parse_on_off(cursor, step->option, "printer acknowledge", line,
                            err, errcap);
    }
    if (strcmp(command, "via_pin") == 0) {
        static const char *const pins[] = {"cb1", "cb2", "ca1", "ca2"};
        static const char *const levels[] = {"high", "low"};
        step->kind = BBC_SCENARIO_STEP_VIA_PIN;
        if (take_word(&cursor, token, sizeof(token), "VIA name", line, err,
                      errcap) != 0) {
            return -1;
        }
        normalize_lower(token);
        if (strcmp(token, "user") != 0) {
            scenario_error(err, errcap, line, "via_pin needs user");
            return -1;
        }
        if (take_option(&cursor, step->name, pins,
                        sizeof(pins) / sizeof(pins[0]), "VIA pin", line, err,
                        errcap) != 0) {
            return -1;
        }
        if (take_option(&cursor, step->option, levels,
                        sizeof(levels) / sizeof(levels[0]), "VIA level",
                        line, err, errcap) != 0) {
            return -1;
        }
        return require_end(cursor, line, err, errcap);
    }
    if (strcmp(command, "stick") == 0) {
        char axis_text[32];
        step->kind = BBC_SCENARIO_STEP_STICK;
        if (take_uint(&cursor, 1u, &step->count, "stick port", line, err,
                      errcap) != 0) {
            return -1;
        }
        for (int axis = 0; axis < 2; axis++) {
            long value;
            if (take_word(&cursor, axis_text, sizeof(axis_text), "stick axis", line,
                          err, errcap) != 0) {
                return -1;
            }
            if (parse_signed_token(axis_text, &value) != 0 || value < -32768 ||
                value > 32767) {
                error_text(err, errcap, line, "stick axis",
                           "expected -32768 to 32767");
                return -1;
            }
            if (axis == 0) {
                step->value1 = value;
            } else {
                step->value2 = value;
            }
        }
        if (take_uint(&cursor, 3u, &step->count2, "stick buttons", line, err,
                      errcap) != 0) {
            return -1;
        }
        step->has_count = 1;
        step->has_value1 = 1;
        step->has_value2 = 1;
        return require_end(cursor, line, err, errcap);
    }
    if (strcmp(command, "cartridge_mode") == 0) {
        static const char *const modes[] = {"rom", "ram", "absent"};
        step->kind = BBC_SCENARIO_STEP_CARTRIDGE_MODE;
        if (take_uint(&cursor, 3u, &step->count, "cartridge socket", line,
                      err, errcap) != 0) {
            return -1;
        }
        step->has_count = 1;
        return parse_one_option(cursor, step->option, modes,
                                sizeof(modes) / sizeof(modes[0]),
                                "cartridge mode", line, err, errcap);
    }
    if (strcmp(command, "expect_cassette_motor") == 0) {
        step->kind = BBC_SCENARIO_STEP_EXPECT_CASSETTE_MOTOR;
        return parse_on_off(cursor, step->option, "cassette motor", line, err,
                            errcap);
    }
    if (strcmp(command, "expect_printer_strobes") == 0) {
        step->kind = BBC_SCENARIO_STEP_EXPECT_PRINTER_STROBES;
        if (take_uint(&cursor, 4294967295u, &step->count, "strobe count",
                      line, err, errcap) != 0) {
            return -1;
        }
        step->has_count = 1;
        return require_end(cursor, line, err, errcap);
    }
    if (strcmp(command, "expect_mem") == 0) {
        step->kind = BBC_SCENARIO_STEP_EXPECT_MEM;
        return parse_expect_mem(cursor, step, line, err, errcap);
    }
    if (strcmp(command, "expect_frame") == 0) {
        step->kind = BBC_SCENARIO_STEP_EXPECT_FRAME;
        if (strlen(cursor) >= sizeof(step->text)) {
            scenario_error(err, errcap, line, "expect_frame line is too long");
            return -1;
        }
        memcpy(step->text, cursor, strlen(cursor) + 1u);
        step->has_text = 1;
        return parse_expect_frame(cursor, line, err, errcap);
    }
    if (strcmp(command, "expect_audio") == 0) {
        step->kind = BBC_SCENARIO_STEP_EXPECT_AUDIO;
        if (strlen(cursor) >= sizeof(step->text)) {
            scenario_error(err, errcap, line, "expect_audio line is too long");
            return -1;
        }
        memcpy(step->text, cursor, strlen(cursor) + 1u);
        step->has_text = 1;
        return parse_expect_audio(cursor, line, err, errcap);
    }
    if (strcmp(command, "expect_metric") == 0) {
        step->kind = BBC_SCENARIO_STEP_EXPECT_METRIC;
        return parse_expect_metric(cursor, line, err, errcap);
    }
    if (strcmp(command, "asset_hash") == 0) {
        step->kind = BBC_SCENARIO_STEP_ASSET_HASH;
        if (take_asset(&cursor, step->name, line, err, errcap) != 0) {
            return -1;
        }
        return require_end(cursor, line, err, errcap);
    }
    error_text(err, errcap, line, command, "unknown step command");
    return -1;
}

static int parse_requires(bbc_scenario_t *scenario, const char *value,
                          unsigned line, char *err, size_t errcap)
{
    char work[BBC_SCENARIO_LINE_MAX];
    char *cursor;

    if (strlen(value) >= sizeof(work)) {
        scenario_error(err, errcap, line, "requires is too long");
        return -1;
    }
    strcpy(work, value);
    cursor = work;
    while (*cursor != '\0') {
        char *comma = strchr(cursor, ',');
        char *item;

        if (comma != NULL) {
            *comma = '\0';
        }
        item = trim(cursor);
        if (*item != '\0') {
            if (!valid_name(item, 1) ||
                strlen(item) >= BBC_SCENARIO_ASSET_NAME_MAX) {
                scenario_error(err, errcap, line,
                               "invalid asset name in requires");
                return -1;
            }
            if (scenario->require_count >= BBC_SCENARIO_MAX_REQUIRES) {
                scenario_error(err, errcap, line,
                               "too many required assets");
                return -1;
            }
            for (size_t i = 0; i < scenario->require_count; i++) {
                if (strcmp(scenario->requires[i], item) == 0) {
                    scenario_error(err, errcap, line,
                                   "duplicate asset in requires");
                    return -1;
                }
            }
            strcpy(scenario->requires[scenario->require_count], item);
            scenario->require_count++;
        }
        if (comma == NULL) {
            break;
        }
        cursor = comma + 1;
    }
    return 0;
}

static int parse_timeout(const char *value, unsigned *out, unsigned line,
                         char *err, size_t errcap)
{
    unsigned long long amount = 0;

    if (*value == '\0') {
        scenario_error(err, errcap, line, "timeout_fields is empty");
        return -1;
    }
    for (size_t i = 0; value[i] != '\0'; i++) {
        if (!is_digit(value[i])) {
            scenario_error(err, errcap, line,
                           "timeout_fields must be a positive integer");
            return -1;
        }
        amount = amount * 10ull + (unsigned)(value[i] - '0');
        if (amount > 4294967295ull) {
            scenario_error(err, errcap, line,
                           "timeout_fields is too large");
            return -1;
        }
    }
    if (amount == 0) {
        scenario_error(err, errcap, line,
                       "timeout_fields must be greater than zero");
        return -1;
    }
    *out = (unsigned)amount;
    return 0;
}

static int parse_header(bbc_scenario_t *scenario, char *key, char *value,
                        unsigned line, char *err, size_t errcap)
{
    if (strcmp(key, "id") == 0) {
        if (!valid_scenario_id(value) ||
            strlen(value) >= BBC_SCENARIO_ID_MAX) {
            scenario_error(err, errcap, line, "invalid scenario id");
            return -1;
        }
        return copy_field(scenario->id, sizeof(scenario->id), value, line,
                          "id", err, errcap);
    }
    if (strcmp(key, "tags") == 0) {
        return copy_field(scenario->tags, sizeof(scenario->tags), value, line,
                          "tags", err, errcap);
    }
    if (strcmp(key, "model") == 0) {
        if (!valid_model(value)) {
            scenario_error(err, errcap, line, "unknown model");
            return -1;
        }
        return copy_field(scenario->model, sizeof(scenario->model), value,
                          line, "model", err, errcap);
    }
    if (strcmp(key, "known_gap") == 0) {
        return copy_field(scenario->known_gap, sizeof(scenario->known_gap),
                          value, line, "known_gap", err, errcap);
    }
    if (strcmp(key, "requires") == 0) {
        return parse_requires(scenario, value, line, err, errcap);
    }
    if (strcmp(key, "timeout_fields") == 0) {
        if (parse_timeout(value, &scenario->timeout_fields, line, err,
                          errcap) != 0) {
            return -1;
        }
        scenario->has_timeout_fields = 1;
        return 0;
    }
    if (strcmp(key, "profile") == 0) {
        scenario->has_profile = 1;
        return copy_field(scenario->profile, sizeof(scenario->profile), value,
                          line, "profile", err, errcap);
    }
    if (strcmp(key, "golden") == 0) {
        scenario->has_golden = 1;
        return copy_field(scenario->golden, sizeof(scenario->golden), value,
                          line, "golden", err, errcap);
    }
    if (strcmp(key, "run_in") == 0) {
        if (!valid_run_in(value)) {
            scenario_error(err, errcap, line,
                           "run_in must be host, pi or both");
            return -1;
        }
        return copy_field(scenario->run_in, sizeof(scenario->run_in), value,
                          line, "run_in", err, errcap);
    }
    scenario_error(err, errcap, line, "unknown header field");
    return -1;
}

static int parse_step(bbc_scenario_t *scenario, char *line, unsigned line_no,
                      char *err, size_t errcap)
{
    bbc_scenario_step_t *step;
    char *p = line;
    char *command;
    char *arg;
    size_t command_len = 0;

    if (scenario->step_count >= BBC_SCENARIO_MAX_STEPS) {
        scenario_error(err, errcap, line_no, "too many steps");
        return -1;
    }
    command = p;
    while (*p != '\0' && !is_space(*p)) {
        command_len++;
        p++;
    }
    if (*p != '\0') {
        *p++ = '\0';
    }
    if (command_len == 0 || command_len >= BBC_SCENARIO_STEP_COMMAND_MAX ||
        !valid_name(command, 0)) {
        scenario_error(err, errcap, line_no, "invalid step command");
        return -1;
    }
    arg = trim(p);

    step = &scenario->steps[scenario->step_count];
    memset(step, 0, sizeof(*step));
    strcpy(step->command, command);
    if (strlen(arg) >= sizeof(step->arg)) {
        scenario_error(err, errcap, line_no, "step argument is too long");
        return -1;
    }
    strcpy(step->arg, arg);

    if (parse_step_args(step, line_no, err, errcap) != 0) {
        return -1;
    }
    if (step->kind == BBC_SCENARIO_STEP_INVALID) {
        scenario_error(err, errcap, line_no, "invalid step");
        return -1;
    }
    scenario->step_count++;
    return 0;
}

int bbc_scenario_parse(const char *text, size_t len, bbc_scenario_t *out,
                       char *err, size_t errcap)
{
    size_t pos = 0;
    unsigned line_no = 0;
    int in_steps = 0;

    if (out == NULL || text == NULL) {
        scenario_error(err, errcap, 0, "null scenario input");
        return -1;
    }
    memset(out, 0, sizeof(*out));

    while (pos < len) {
        size_t start = pos;
        size_t line_len;
        char line[BBC_SCENARIO_LINE_MAX];
        char *trimmed;

        while (pos < len && text[pos] != '\n') {
            pos++;
        }
        line_len = pos - start;
        if (pos < len && text[pos] == '\n') {
            pos++;
        }
        line_no++;
        if (line_len >= sizeof(line)) {
            scenario_error(err, errcap, line_no, "line is too long");
            return -1;
        }
        memcpy(line, text + start, line_len);
        line[line_len] = '\0';
        if (line_len > 0 && line[line_len - 1u] == '\r') {
            line[line_len - 1u] = '\0';
        }

        trimmed = trim(line);
        if (*trimmed == '\0' || *trimmed == '#') {
            continue;
        }

        if (!in_steps) {
            char *colon = strchr(trimmed, ':');
            char *key;
            char *value;

            if (colon == NULL) {
                scenario_error(err, errcap, line_no,
                               "expected a header field or steps:");
                return -1;
            }
            *colon = '\0';
            key = trim(trimmed);
            value = trim(colon + 1);
            if (strcmp(key, "steps") == 0) {
                if (*value != '\0') {
                    scenario_error(err, errcap, line_no,
                                   "steps: takes no value");
                    return -1;
                }
                if (out->has_steps) {
                    scenario_error(err, errcap, line_no,
                                   "duplicate steps: header");
                    return -1;
                }
                out->has_steps = 1;
                in_steps = 1;
            } else if (*key == '\0' || !valid_name(key, 0)) {
                scenario_error(err, errcap, line_no, "invalid header field");
                return -1;
            } else if (parse_header(out, key, value, line_no, err, errcap) !=
                       0) {
                return -1;
            }
        } else {
            if (parse_step(out, trimmed, line_no, err, errcap) != 0) {
                return -1;
            }
        }
    }

    if (out->id[0] == '\0') {
        scenario_error(err, errcap, 0, "missing required header field: id");
        return -1;
    }
    if (out->model[0] == '\0') {
        scenario_error(err, errcap, 0, "missing required header field: model");
        return -1;
    }
    if (out->run_in[0] == '\0') {
        scenario_error(err, errcap, 0,
                       "missing required header field: run_in");
        return -1;
    }
    if (!out->has_steps || out->step_count == 0) {
        scenario_error(err, errcap, 0, "scenario has no steps");
        return -1;
    }
    if (!out->has_timeout_fields) {
        out->timeout_fields = 400;
        out->has_timeout_fields = 1;
    }
    return 0;
}

int bbc_scenario_load_file(const char *path, bbc_scenario_t *out, char *err,
                           size_t errcap)
{
    uint8_t *buffer;
    size_t size = 0;
    int result;

    if (path == NULL) {
        scenario_error(err, errcap, 0, "null scenario path");
        return -1;
    }
    buffer = bbc_platform_read_file(path, &size);
    if (buffer == NULL) {
        scenario_error(err, errcap, 0, "cannot open scenario file");
        return -1;
    }
    if (size == 0 || size > 65535u) {
        free(buffer);
        scenario_error(err, errcap, 0,
                       "scenario file is empty or too large");
        return -1;
    }
    result = bbc_scenario_parse((const char *)buffer, size, out, err, errcap);
    free(buffer);
    return result;
}

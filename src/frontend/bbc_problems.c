#include "bbc_problems.h"

#include "format.h"

#include <string.h>

typedef struct
{
    uint8_t level;
    uint8_t source;
    const char *what;
    const char *fix;
} prob_text_t;

static const prob_text_t k_text[BBC_PROB_CODES] = {
    [BBC_PROB_INI_SECTION_BAD] = {BBC_PROB_WARN, BBC_PROB_SRC_CONFIG,
        "Section header not understood",
        "Write a header as [modelb], [bplus], [master128] or [electron] on a line of its own."},
    [BBC_PROB_INI_SECTION_UNKNOWN] = {BBC_PROB_WARN, BBC_PROB_SRC_CONFIG,
        "Unknown machine section",
        "Use [modelb], [bplus], [master128] or [electron]. The settings under it were skipped."},
    [BBC_PROB_INI_NO_EQUALS] = {BBC_PROB_WARN, BBC_PROB_SRC_CONFIG,
        "Line is not a setting",
        "Write settings as name = value, or start a comment line with #."},
    [BBC_PROB_INI_TOO_LONG] = {BBC_PROB_WARN, BBC_PROB_SRC_CONFIG,
        "Name or value too long",
        "Shorten it. A path may be up to 255 characters."},
    [BBC_PROB_INI_KEY_UNKNOWN] = {BBC_PROB_WARN, BBC_PROB_SRC_CONFIG,
        "Setting not known",
        "Check the spelling against docs/ or save the settings from the menu to see the names."},
    [BBC_PROB_INI_VALUE_BAD] = {BBC_PROB_WARN, BBC_PROB_SRC_CONFIG,
        "Value not accepted",
        "Use a value the setting allows; the menu shows the choices."},
    [BBC_PROB_INI_NO_SECTION] = {BBC_PROB_WARN, BBC_PROB_SRC_CONFIG,
        "Setting skipped: its section header is wrong",
        "Correct the section header above it."},
    [BBC_PROB_INI_EXPANSION_CLASH] = {BBC_PROB_WARN, BBC_PROB_SRC_CONFIG,
        "Expansion left out: it cannot be fitted with the others",
        "The file asks for a set that does not fit together. Settings are kept in the order Plus 1, Plus 3, AP5, First Byte, Ramtop cards, boards, then add-ons; the first that fits wins. Change the set in the menu and save."},
    [BBC_PROB_ROM_SYSTEM_MISSING] = {BBC_PROB_ERROR, BBC_PROB_SRC_BUILD,
        "System ROM not found",
        "Copy the ROM to that name on the card, or choose another in the menu under ROMs."},
    [BBC_PROB_ROM_SYSTEM_SIZE] = {BBC_PROB_ERROR, BBC_PROB_SRC_BUILD,
        "System ROM is the wrong size",
        "Use a whole image: 16 KB or 32 KB for the Model B, B+ and Electron, 128 KB for the Master 128."},
    [BBC_PROB_ROM_SYSTEM_BAD] = {BBC_PROB_ERROR, BBC_PROB_SRC_BUILD,
        "System ROM is not an operating system image",
        "Check that the file is the OS ROM for this machine and not a language or filing system ROM."},
    [BBC_PROB_ROM_MISSING] = {BBC_PROB_WARN, BBC_PROB_SRC_BUILD,
        "ROM not found; its slot is empty",
        "Copy the ROM to that name on the card, or take it out of the ROM list in the menu."},
    [BBC_PROB_ROM_SIZE] = {BBC_PROB_WARN, BBC_PROB_SRC_BUILD,
        "ROM is the wrong size; its slot is empty",
        "A sideways ROM is 8 KB or 16 KB, a cartridge ROM 16 KB or 32 KB."},
    [BBC_PROB_ROM_CARRIER] = {BBC_PROB_WARN, BBC_PROB_SRC_BUILD,
        "ROM needs a carrier board; its slot is empty",
        "Set slotN_carrier in acorn.ini to the board it sits on, or use an image the list knows."},
    [BBC_PROB_ROM_HALF] = {BBC_PROB_WARN, BBC_PROB_SRC_BUILD,
        "ROM file is only part of an image; its slot is empty",
        "Use the whole image, which the carrier board switches between its banks."},
    [BBC_PROB_HD_MISSING] = {BBC_PROB_WARN, BBC_PROB_SRC_BUILD,
        "Hard disc image not found; the drive is not fitted",
        "Copy the image to that name on the card, or choose another in the menu."},
    [BBC_PROB_HD_BAD] = {BBC_PROB_WARN, BBC_PROB_SRC_BUILD,
        "Hard disc image cannot be used; the drive is not fitted",
        "The image must be a whole SCSI or IDE disc image with a size the controller accepts."},
    [BBC_PROB_ROM_NOT_FITTED] = {BBC_PROB_WARN, BBC_PROB_SRC_BUILD,
        "ROM not loaded",
        "Move it to a free ROM slot in the menu."},
    [BBC_PROB_TUBE_NO_ROM] = {BBC_PROB_WARN, BBC_PROB_SRC_BUILD,
        "Tube not fitted: a ROM it needs is missing",
        "Add the Tube host ROM or the client ROM named, or choose Tube off in the menu."},
    [BBC_PROB_ADDON_NOT_FITTED] = {BBC_PROB_WARN, BBC_PROB_SRC_BUILD,
        "Add-on not fitted",
        "Choose a board or machine that can hold it, or remove it in the menu."},
    [BBC_PROB_NO_MEMORY] = {BBC_PROB_WARN, BBC_PROB_SRC_BUILD,
        "Not enough memory for an add-on",
        "Turn off other add-ons or lower the RAM or JIM RAM size."},
    [BBC_PROB_MACHINE_NO_MEMORY] = {BBC_PROB_ERROR, BBC_PROB_SRC_BUILD,
        "Not enough memory to create the machine",
        "Turn off add-ons or lower the RAM size in the menu, then apply."},
    [BBC_PROB_DISC_FAIL] = {BBC_PROB_WARN, BBC_PROB_SRC_MEDIA,
        "Disc image not inserted",
        "Check the file is on the card and is a whole .ssd, .dsd, .adf, .adm, .adl, .hfe or .fsd image."},
    [BBC_PROB_MMB_FAIL] = {BBC_PROB_WARN, BBC_PROB_SRC_MEDIA,
        "MMC image not attached",
        "Check the file is on the card and is a whole MMB image."},
    [BBC_PROB_NO_KEYBOARD] = {BBC_PROB_WARN, BBC_PROB_SRC_INPUT,
        "No keyboard attached",
        "Plug in a USB keyboard, or use the remote display for keys and the screen."},
    [BBC_PROB_REMOTE_NO_PASSWORD] = {BBC_PROB_WARN, BBC_PROB_SRC_NETWORK,
        "Remote display has no password; anyone on the network can view and type",
        "Set remote_password in acorn.ini."},
    [BBC_PROB_CONTROL_NO_PASSWORD] = {BBC_PROB_WARN, BBC_PROB_SRC_NETWORK,
        "Control port has no password; anyone on the network has full access",
        "Set control_password in acorn.ini."},
    [BBC_PROB_CARD_NOT_MOUNTED] = {BBC_PROB_ERROR, BBC_PROB_SRC_CARD,
        "The SD card could not be read",
        "Reseat the card, or write it again with the card builder; the card must be FAT32 or FAT16 with a boot partition first."},
    [BBC_PROB_REMOTE_FAILED] = {BBC_PROB_WARN, BBC_PROB_SRC_NETWORK,
        "Remote display not available",
        "Check the network cable or the Wi-Fi settings, then restart."},
    [BBC_PROB_CONTROL_FAILED] = {BBC_PROB_WARN, BBC_PROB_SRC_NETWORK,
        "Control port not available",
        "Check the network cable or the Wi-Fi settings, then restart."},
    [BBC_PROB_NTP_FAILED] = {BBC_PROB_WARN, BBC_PROB_SRC_NETWORK,
        "The clock could not be set from the network",
        "Check ntp_server and that the network can reach it; the clock keeps its default or the time set by hand."},
    [BBC_PROB_CRASH_RECORD] = {BBC_PROB_WARN, BBC_PROB_SRC_CARD,
        "The last run ended in a crash",
        "Read it with `log last` on the control port, or from CRASH.TXT on the card; `log last clear` deletes it."},
    [BBC_PROB_TAPE_FAIL] = {BBC_PROB_WARN, BBC_PROB_SRC_MEDIA,
        "Tape image not loaded",
        "Check the file is on the card and is a .uef, .csw or .wav tape."},
    [BBC_PROB_PLUS3_NO_ROM] = {BBC_PROB_WARN, BBC_PROB_SRC_BUILD,
        "Plus 3 has no ADFS ROM; its discs cannot be read",
        "Copy the Electron ADFS ROM to the card as ELKADFS.ROM, fit one in the menu under ROMs, or turn the Plus 3 off."},
    [BBC_PROB_PLUS3_NO_DFS] = {BBC_PROB_WARN, BBC_PROB_SRC_BUILD,
        "Plus 3 has no DFS ROM; DFS discs cannot be read",
        "Copy the Electron DFS ROM to the card as ELKDFS.ROM and keep bank 0 free of cartridges and slot0, or turn the Plus 3 DFS ROM off."},
};

static const char *const k_ids[BBC_PROB_CODES] = {
    "ini_section_bad",
    "ini_section_unknown",
    "ini_no_equals",
    "ini_too_long",
    "ini_key_unknown",
    "ini_value_bad",
    "ini_no_section",
    "ini_expansion_clash",
    "rom_system_missing",
    "rom_system_size",
    "rom_system_bad",
    "rom_missing",
    "rom_size",
    "rom_carrier",
    "rom_half",
    "hd_missing",
    "hd_bad",
    "rom_not_fitted",
    "tube_no_rom",
    "addon_not_fitted",
    "no_memory",
    "machine_no_memory",
    "disc_fail",
    "mmb_fail",
    "tape_fail",
    "no_keyboard",
    "remote_no_password",
    "control_no_password",
    "card_not_mounted",
    "remote_failed",
    "control_failed",
    "ntp_failed",
    "plus3_no_rom",
    "plus3_no_dfs",
    "crash_record"
};

static const char *const k_sources[BBC_PROB_SRCS] = {
    "config", "build", "media", "card", "network", "input"};

const char *bbc_problem_id(bbc_prob_code_t code)
{
    return (unsigned)code < BBC_PROB_CODES ? k_ids[code] : "";
}

const char *bbc_problem_source_name(bbc_prob_src_t source)
{
    return (unsigned)source < BBC_PROB_SRCS ? k_sources[source] : "";
}

static bbc_problem_t s_list[BBC_PROB_MAX];
static size_t s_count;
static size_t s_dropped[BBC_PROB_SRCS];

static void copy(char *dst, size_t cap, const char *src)
{
    size_t n = src != NULL ? strlen(src) : 0u;

    if (n >= cap)
    {
        n = cap - 1u;
    }
    if (n > 0u)
    {
        memcpy(dst, src, n);
    }
    dst[n] = '\0';
}

static size_t count_source(bbc_prob_src_t source)
{
    size_t n = 0;

    for (size_t i = 0; i < s_count; i++)
    {
        n += s_list[i].source == (uint8_t)source;
    }
    return n;
}

int bbc_problems_add(bbc_prob_code_t code, const char *file, uint32_t line,
                     const char *detail)
{
    bbc_problem_t *p;

    if ((unsigned)code >= BBC_PROB_CODES)
    {
        return -1;
    }
    if (s_count == BBC_PROB_MAX ||
        (k_text[code].source == BBC_PROB_SRC_CONFIG &&
         count_source(BBC_PROB_SRC_CONFIG) >= BBC_PROB_CONFIG_MAX))
    {
        s_dropped[k_text[code].source]++;
        return -1;
    }
    p = &s_list[s_count++];
    p->code = (uint8_t)code;
    p->level = k_text[code].level;
    p->source = k_text[code].source;
    p->line = line;
    copy(p->file, sizeof(p->file), file);
    copy(p->detail, sizeof(p->detail), detail);
    return 0;
}

void bbc_problems_clear(void)
{
    s_count = 0;
    memset(s_dropped, 0, sizeof(s_dropped));
}

void bbc_problems_clear_source(bbc_prob_src_t source)
{
    size_t keep = 0;

    for (size_t i = 0; i < s_count; i++)
    {
        if (s_list[i].source != (uint8_t)source)
        {
            s_list[keep++] = s_list[i];
        }
    }
    s_count = keep;
    s_dropped[source] = 0;
}

void bbc_problems_clear_code(bbc_prob_code_t code)
{
    size_t keep = 0;

    for (size_t i = 0; i < s_count; i++)
    {
        if (s_list[i].code != (uint8_t)code)
        {
            s_list[keep++] = s_list[i];
        }
    }
    s_count = keep;
}

void bbc_problems_clear_file(const char *file)
{
    size_t keep = 0;

    for (size_t i = 0; i < s_count; i++)
    {
        if (strcmp(s_list[i].file, file) != 0)
        {
            s_list[keep++] = s_list[i];
        }
    }
    s_count = keep;
}

size_t bbc_problems_count(void)
{
    return s_count;
}

int bbc_problems_has(bbc_prob_code_t code)
{
    for (size_t i = 0; i < s_count; i++)
    {
        if (s_list[i].code == (uint8_t)code)
        {
            return 1;
        }
    }
    return 0;
}

size_t bbc_problems_errors(void)
{
    size_t n = 0;

    for (size_t i = 0; i < s_count; i++)
    {
        n += s_list[i].level == BBC_PROB_ERROR;
    }
    return n;
}

size_t bbc_problems_dropped(void)
{
    size_t n = 0;

    for (size_t i = 0; i < BBC_PROB_SRCS; i++)
    {
        n += s_dropped[i];
    }
    return n;
}

size_t bbc_problems_dropped_text(char *out, size_t cap)
{
    size_t dropped = bbc_problems_dropped();
    int n;

    if (cap == 0u)
    {
        return 0;
    }
    out[0] = '\0';
    if (dropped == 0u)
    {
        return 0;
    }
    n = bbc_snprintf(out, cap,
                     "%u more problem%s not listed. Fix those above and "
                     "restart to see them.",
                     (unsigned)dropped, dropped == 1u ? " is" : "s are");
    return n < 0 ? 0u : (size_t)n < cap ? (size_t)n : cap - 1u;
}

const bbc_problem_t *bbc_problems_get(size_t index)
{
    return index < s_count ? &s_list[index] : NULL;
}

const char *bbc_problem_what(bbc_prob_code_t code)
{
    return (unsigned)code < BBC_PROB_CODES ? k_text[code].what : "";
}

const char *bbc_problem_fix(bbc_prob_code_t code)
{
    return (unsigned)code < BBC_PROB_CODES ? k_text[code].fix : "";
}

size_t bbc_problem_text(const bbc_problem_t *p, char *out, size_t cap)
{
    int n;

    if (cap == 0u)
    {
        return 0;
    }
    n = bbc_snprintf(out, cap, "%s%s%s", bbc_problem_what((bbc_prob_code_t)p->code),
                     p->detail[0] != '\0' ? ": " : "", p->detail);
    return n < 0 ? 0u : (size_t)n < cap ? (size_t)n : cap - 1u;
}

size_t bbc_problem_summary(const bbc_problem_t *p, char *out, size_t cap)
{
    char where[BBC_PROB_FILE_MAX + 24];
    int n;

    if (cap == 0u)
    {
        return 0;
    }
    where[0] = '\0';
    if (p->file[0] != '\0')
    {
        if (p->line != 0u)
        {
            (void)bbc_snprintf(where, sizeof(where), " (%s, line %u)", p->file,
                               (unsigned)p->line);
        }
        else
        {
            (void)bbc_snprintf(where, sizeof(where), " (%s)", p->file);
        }
    }
    n = (int)bbc_problem_text(p, out, cap);
    if ((size_t)n + 1u < cap)
    {
        n += bbc_snprintf(out + n, cap - (size_t)n, "%s", where);
    }
    return (size_t)n < cap ? (size_t)n : cap - 1u;
}

size_t bbc_wrap(const char *text, unsigned width, unsigned indent,
                bbc_wrap_emit_fn emit, void *context)
{
    char line[160];
    size_t lines = 0;
    size_t used = 0;
    unsigned lead = 0;

    if (width < 2u)
    {
        return 0;
    }
    if (width >= sizeof(line))
    {
        width = (unsigned)sizeof(line) - 1u;
    }
    if (indent >= width)
    {
        indent = 0;
    }
    while (*text != '\0')
    {
        const char *end;
        size_t word;

        while (*text == ' ')
        {
            text++;
        }
        if (*text == '\0')
        {
            break;
        }
        end = text;
        while (*end != '\0' && *end != ' ')
        {
            end++;
        }
        word = (size_t)(end - text);
        for (;;)
        {
            size_t room = width - lead;
            size_t need = used == 0u ? word : used + 1u + word;

            if (need <= room)
            {
                if (used != 0u)
                {
                    line[lead + used++] = ' ';
                }
                memcpy(line + lead + used, text, word);
                used += word;
                break;
            }
            if (used != 0u)
            {
                /* The word starts the next line. */
                line[lead + used] = '\0';
                emit(context, line);
                lines++;
                used = 0;
                lead = indent;
                memset(line, ' ', lead);
                continue;
            }
            /* A word longer than the line: split it. */
            memcpy(line + lead, text, room);
            line[lead + room] = '\0';
            emit(context, line);
            lines++;
            text += room;
            word -= room;
            lead = indent;
            memset(line, ' ', lead);
        }
        text = end;
    }
    if (used != 0u)
    {
        line[lead + used] = '\0';
        emit(context, line);
        lines++;
    }
    return lines;
}

typedef struct
{
    char *out;
    size_t cap;
    size_t len;
} sink_t;

static void sink_line(void *context, const char *line)
{
    sink_t *s = context;
    size_t n = strlen(line);

    if (s->len + n + 1u >= s->cap)
    {
        return;
    }
    memcpy(s->out + s->len, line, n);
    s->len += n;
    s->out[s->len++] = '\n';
    s->out[s->len] = '\0';
}

size_t bbc_problems_format(char *out, size_t cap, unsigned width)
{
    sink_t s = {out, cap, 0};
    char text[BBC_PROB_FILE_MAX + BBC_PROB_DETAIL_MAX + 160];

    if (cap == 0u)
    {
        return 0;
    }
    out[0] = '\0';
    for (size_t i = 0; i < s_count; i++)
    {
        const bbc_problem_t *p = &s_list[i];

        (void)bbc_snprintf(text, sizeof(text), "%s: ",
                           p->level == BBC_PROB_ERROR ? "Error" : "Warning");
        (void)bbc_problem_summary(p, text + strlen(text),
                                  sizeof(text) - strlen(text));
        (void)bbc_wrap(text, width, 2u, sink_line, &s);
        (void)bbc_snprintf(text, sizeof(text), "Fix: %s",
                           bbc_problem_fix((bbc_prob_code_t)p->code));
        (void)bbc_wrap(text, width, 2u, sink_line, &s);
    }
    if (bbc_problems_dropped_text(text, sizeof(text)) > 0u)
    {
        (void)bbc_wrap(text, width, 2u, sink_line, &s);
    }
    return s.len;
}

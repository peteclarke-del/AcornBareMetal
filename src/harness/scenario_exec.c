#include "scenario_exec.h"

#include "bbc_config.h"

#include "acorn_machine.h"
#include "bus_jim.h"
#include "tape_file.h"
#include "bus_scsi.h"
#include "bus_music5000.h"
#include "bus_beebsid.h"
#include "elk_exp.h"
#include "format.h"
#include "platform.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SNAPSHOT_SIZE ((BBC_MACHINE_TEXT_ROWS * (BBC_MACHINE_TEXT_COLS + 1)) + 1)


/* A hard disc image of 'sectors' sectors held in memory, each byte the sum of
 * its sector number times three and its offset in the sector. */
typedef struct
{
    bus_scsi_backing_t backing;
    uint8_t *data;
} scsi_pattern_t;

static int pattern_read(void *ctx, uint64_t off, uint8_t *buf, size_t len)
{
    const scsi_pattern_t *p = (const scsi_pattern_t *)ctx;

    if (off + len > p->backing.size)
    {
        return -1;
    }
    memcpy(buf, p->data + off, len);
    return 0;
}

static int pattern_write(void *ctx, uint64_t off, const uint8_t *buf, size_t len)
{
    scsi_pattern_t *p = (scsi_pattern_t *)ctx;

    if (off + len > p->backing.size)
    {
        return -1;
    }
    memcpy(p->data + off, buf, len);
    return 0;
}

static void pattern_close(void *ctx)
{
    scsi_pattern_t *p = (scsi_pattern_t *)ctx;

    free(p->data);
    free(p);
}

static scsi_pattern_t *scsi_pattern_create(unsigned sectors)
{
    scsi_pattern_t *p;

    if (sectors < 1u || sectors > 4096u)
    {
        return NULL;
    }
    p = (scsi_pattern_t *)calloc(1, sizeof(*p));
    if (p == NULL)
    {
        return NULL;
    }
    p->data = (uint8_t *)malloc((size_t)sectors * BUS_SCSI_SECTOR);
    if (p->data == NULL)
    {
        free(p);
        return NULL;
    }
    for (size_t i = 0; i < (size_t)sectors * BUS_SCSI_SECTOR; i++)
    {
        p->data[i] = (uint8_t)((i / BUS_SCSI_SECTOR) * 3u + i % BUS_SCSI_SECTOR);
    }
    p->backing.ctx = p;
    p->backing.read = pattern_read;
    p->backing.write = pattern_write;
    p->backing.close = pattern_close;
    p->backing.size = (uint64_t)sectors * BUS_SCSI_SECTOR;
    return p;
}

/* The SCSI adapter built by the scsi profile, for insert hdd. It belongs to
 * the machine and is dropped with it. */
static bus_scsi_t *scenario_scsi;

static void set_detail(char *detail, size_t cap, const char *text)
{
    if (detail != NULL && cap > 0)
    {
        (void)bbc_snprintf(detail, cap, "%s", text);
    }
}

static int bytes_match_pattern(const uint8_t *data, size_t size,
                               const char *pattern)
{
    size_t plen = strlen(pattern);
    int anchored = 0;

    if (plen >= 2u && pattern[0] == '^' && pattern[plen - 1u] == '$')
    {
        anchored = 1;
        pattern++;
        plen -= 2u;
    }
    if (anchored != 0)
    {
        return size == plen && (plen == 0u || memcmp(data, pattern, plen) == 0);
    }
    if (plen == 0u)
    {
        return 1;
    }
    if (size < plen)
    {
        return 0;
    }
    for (size_t i = 0; i + plen <= size; i++)
    {
        if (memcmp(data + i, pattern, plen) == 0)
        {
            return 1;
        }
    }
    return 0;
}

static int text_match_pattern(const char *text, const char *pattern)
{
    size_t plen = strlen(pattern);
    int anchored = 0;

    if (plen >= 2u && pattern[0] == '^' && pattern[plen - 1u] == '$')
    {
        anchored = 1;
        pattern++;
        plen -= 2u;
    }
    if (anchored != 0)
    {
        return strlen(text) == plen &&
               (plen == 0u || memcmp(text, pattern, plen) == 0);
    }
    return strstr(text, pattern) != NULL;
}

static int text_snapshot_contains(const acorn_machine_t *machine,
                                  const char *pattern)
{
    char snapshot[SNAPSHOT_SIZE];

    acorn_machine_text_snapshot(machine, snapshot, sizeof(snapshot));
    return text_match_pattern(snapshot, pattern);
}

static uint8_t *read_asset_file(const char *path, size_t *size_out)
{
    return bbc_platform_read_file(path, size_out);
}

/* Fits a hard disc image read from a file, read-only so the asset stays as
 * it was. The image is held in memory, as the floppy images are. */
static bbc_scenario_exec_result_t insert_hdd(
    const bbc_scenario_step_t *step, size_t index,
    bbc_scenario_asset_path_fn asset_path, void *asset_user, char *detail,
    size_t detail_cap)
{
    char path[768];
    scsi_pattern_t *img;
    uint8_t *file;
    size_t size = 0;

    if (scenario_scsi == NULL || step->count >= BUS_SCSI_LUNS)
    {
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (insert hdd): needs profile scsi and a "
                           "drive from 0 to 7",
                           index + 1);
        return BBC_SCENARIO_EXEC_UNSUPPORTED;
    }
    if (asset_path == NULL ||
        asset_path(asset_user, step->name, path, sizeof(path)) != 0)
    {
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (insert hdd): cannot resolve %s",
                           index + 1, step->name);
        return BBC_SCENARIO_EXEC_FAIL;
    }
    file = read_asset_file(path, &size);
    img = file != NULL ? (scsi_pattern_t *)calloc(1, sizeof(*img)) : NULL;
    if (img == NULL || size < BUS_SCSI_SECTOR)
    {
        free(file);
        free(img);
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (insert hdd): cannot read %s", index + 1,
                           step->name);
        return BBC_SCENARIO_EXEC_FAIL;
    }
    img->data = file;
    img->backing.ctx = img;
    img->backing.read = pattern_read;
    img->backing.write = pattern_write;
    img->backing.close = pattern_close;
    img->backing.size = size;
    if (bus_scsi_attach(scenario_scsi, step->count, &img->backing, NULL, 0,
                        0) != 0)
    {
        pattern_close(img);
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (insert hdd): %s is not usable",
                           index + 1, step->name);
        return BBC_SCENARIO_EXEC_FAIL;
    }
    return BBC_SCENARIO_EXEC_PASS;
}

/* Disc images in the drives. The machine writes to these copies, so the
 * asset files stay as they were. */
static uint8_t *scenario_discs[2];

/* The MMB container on the user port: a memory copy of the asset. */
static uint8_t *scenario_mmb;

static int mmb_read(void *ctx, uint64_t offset, uint8_t *buf, size_t len)
{
    (void)ctx;
    memcpy(buf, scenario_mmb + offset, len);
    return 0;
}

static int mmb_write(void *ctx, uint64_t offset, const uint8_t *buf,
                     size_t len)
{
    (void)ctx;
    memcpy(scenario_mmb + offset, buf, len);
    return 0;
}

/* Cassette captures made by capture_tape, in the capture text format, kept
 * for replay_tape until the scenario ends. */
#define TAPE_CAPTURE_MAX 4
static struct
{
    char name[BBC_SCENARIO_STEP_NAME_MAX];
    char *text;
    size_t len;
} scenario_tapes[TAPE_CAPTURE_MAX];

static void destroy_machine(acorn_machine_t *machine)
{
    acorn_machine_destroy(machine);
    for (size_t i = 0; i < 2; i++)
    {
        free(scenario_discs[i]);
        scenario_discs[i] = NULL;
    }
    free(scenario_mmb);
    scenario_mmb = NULL;
    scenario_scsi = NULL;
    for (size_t i = 0; i < TAPE_CAPTURE_MAX; i++)
    {
        free(scenario_tapes[i].text);
        scenario_tapes[i].text = NULL;
        scenario_tapes[i].name[0] = '\0';
    }
}

/* The slot a capture called name goes in: its own, else a free one. */
static size_t tape_slot(const char *name)
{
    for (size_t i = 0; i < TAPE_CAPTURE_MAX; i++)
    {
        if (scenario_tapes[i].text == NULL ||
            strcmp(scenario_tapes[i].name, name) == 0)
        {
            return i;
        }
    }
    return TAPE_CAPTURE_MAX;
}

/* Keep what the program saved as a blank UEF with the new chunks added. */
static int capture_uef(const acorn_machine_t *machine, const char *name)
{
    size_t slot = tape_slot(name);
    size_t chunks_len;
    const uint8_t *chunks = acorn_machine_tape_saved(machine, &chunks_len);
    uint8_t *blank;
    uint8_t *file;
    size_t blank_len;
    size_t file_len;
    int rc;

    if (slot == TAPE_CAPTURE_MAX || chunks == NULL ||
        tape_file_blank(&blank, &blank_len) != TAPE_FILE_OK)
    {
        return -1;
    }
    rc = tape_file_append(blank, blank_len, chunks, chunks_len, &file,
                          &file_len);
    free(blank);
    if (rc != TAPE_FILE_OK)
    {
        return -1;
    }
    free(scenario_tapes[slot].text);
    scenario_tapes[slot].text = (char *)file;
    scenario_tapes[slot].len = file_len;
    (void)bbc_snprintf(scenario_tapes[slot].name,
                       sizeof(scenario_tapes[slot].name), "%s", name);
    return 0;
}

static int capture_tape(const acorn_machine_t *machine, const char *name)
{
    size_t count;
    int level;
    uint64_t duration;
    const uint64_t *edges =
        acorn_machine_tape_output(machine, &count, &level, &duration);
    size_t slot = tape_slot(name);
    size_t cap = 160u + count * 24u;
    size_t len;
    char *text;

    text = slot < TAPE_CAPTURE_MAX ? (char *)malloc(cap) : NULL;
    if (text == NULL)
    {
        return -1;
    }
    len = (size_t)bbc_snprintf(text, cap,
                               "BBC-CASSETTE-CAPTURE 1\nclock_hz 16000000\n"
                               "initial_level %d\nduration_ticks %llu\n"
                               "transitions %zu\n",
                               level, (unsigned long long)duration, count);
    for (size_t i = 0; i < count && len < cap; i++)
    {
        level ^= 1;
        len += (size_t)bbc_snprintf(text + len, cap - len, "%llu %d\n",
                                    (unsigned long long)edges[i], level);
    }
    free(scenario_tapes[slot].text);
    scenario_tapes[slot].text = text;
    scenario_tapes[slot].len = len < cap ? len : cap - 1u;
    (void)bbc_snprintf(scenario_tapes[slot].name,
                       sizeof(scenario_tapes[slot].name), "%s", name);
    return 0;
}

static int replay_tape(acorn_machine_t *machine, const char *name)
{
    for (size_t i = 0; i < TAPE_CAPTURE_MAX; i++)
    {
        if (scenario_tapes[i].text != NULL &&
            strcmp(scenario_tapes[i].name, name) == 0)
        {
            return acorn_machine_load_tape(
                machine, (const uint8_t *)scenario_tapes[i].text,
                scenario_tapes[i].len, NULL, 0);
        }
    }
    return -1;
}

#define AUDIO_TAKE 8192u
#define AUDIO_WINDOW 4096u

static int16_t audio_samples[AUDIO_TAKE];

static uint64_t isqrt(uint64_t v)
{
    uint64_t r = 0;
    uint64_t bit = (uint64_t)1 << 62;

    while (bit > v)
    {
        bit >>= 2;
    }
    while (bit != 0u)
    {
        if (v >= r + bit)
        {
            v -= r + bit;
            r = (r >> 1) + bit;
        }
        else
        {
            r >>= 1;
        }
        bit >>= 2;
    }
    return r;
}

static int parse_long(const char **p, long *out)
{
    const char *s = *p;
    int neg = 0;
    long v = 0;

    if (*s == '-')
    {
        neg = 1;
        s++;
    }
    if (*s < '0' || *s > '9')
    {
        return -1;
    }
    while (*s >= '0' && *s <= '9')
    {
        v = v * 10 + (*s - '0');
        s++;
    }
    *out = neg ? -v : v;
    *p = s;
    return 0;
}

/* Check the newest AUDIO_WINDOW samples (about 85 ms) against each
 * key=LO..HI range in the step: rms and freq are measured about the mean,
 * min and max on the raw samples. The samples are consumed. */
/* The audio the machine made, with a 1 MHz bus synth's stereo folded to mono
 * the way a single speaker would hear it. */
static size_t take_mono(acorn_machine_t *machine)
{
    enum { CHUNK = 2048 };
    int16_t lr[2 * CHUNK];
    size_t total = 0;
    size_t n;

    while ((n = acorn_machine_take_audio_stereo(machine, lr, CHUNK)) > 0)
    {
        if (total + n > AUDIO_TAKE)
        {
            size_t drop = total + n - AUDIO_TAKE;

            memmove(audio_samples, audio_samples + drop,
                    (total - drop) * sizeof(audio_samples[0]));
            total -= drop;
        }
        for (size_t i = 0; i < n; i++)
        {
            audio_samples[total++] =
                (int16_t)(((int)lr[2 * i] + (int)lr[2 * i + 1]) / 2);
        }
    }
    return total;
}

/* 64 bit FNV-1a over the region size and its pixel bytes. */
static uint64_t frame_fnv(const bbc_frame_t *frame, unsigned long x,
                          unsigned long y, unsigned long w, unsigned long h)
{
    uint64_t hash = 14695981039346656037ull;

    hash = (hash ^ w) * 1099511628211ull;
    hash = (hash ^ h) * 1099511628211ull;
    for (unsigned long row = y; row < y + h; row++)
    {
        const uint8_t *px = frame->pixels + row * frame->width + x;

        for (unsigned long col = 0; col < w; col++)
        {
            hash = (hash ^ px[col]) * 1099511628211ull;
        }
    }
    return hash;
}

/* A 64 bit FNV-1a hash of the frame size and pixels, over the whole frame or
 * a region given as x,y,w,h. The hash is the 16 hex digits in the step, and a
 * mismatch reports the actual one. */
static bbc_scenario_exec_result_t step_expect_frame(
    acorn_machine_t *machine, const bbc_scenario_step_t *step, size_t index,
    char *detail, size_t detail_cap)
{
    static bbc_frame_t frame;
    static const char digits[] = "0123456789abcdef";
    const char *want = strstr(step->text, "hash=");
    const char *region = strstr(step->text, "region=");
    unsigned long x = 0;
    unsigned long y = 0;
    unsigned long w;
    unsigned long h;
    uint64_t hash;
    char actual[17];

    acorn_machine_render(machine, &frame);
    w = frame.width;
    h = frame.height;
    if (region != NULL)
    {
        char *end;

        region += 7;
        x = strtoul(region, &end, 10);
        y = *end == ',' ? strtoul(end + 1, &end, 10) : 0ul;
        w = *end == ',' ? strtoul(end + 1, &end, 10) : 0ul;
        h = *end == ',' ? strtoul(end + 1, &end, 10) : 0ul;
        if (w == 0ul || h == 0ul || x + w > frame.width ||
            y + h > frame.height)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_frame): region outside the "
                               "%ux%u frame",
                               index + 1, (unsigned)frame.width,
                               (unsigned)frame.height);
            return BBC_SCENARIO_EXEC_FAIL;
        }
    }
    hash = frame_fnv(&frame, x, y, w, h);
    for (int i = 0; i < 16; i++)
    {
        actual[i] = digits[(hash >> (60 - 4 * i)) & 15u];
    }
    actual[16] = '\0';
    if (want == NULL)
    {
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (expect_frame): hash=%s (%lux%lu)",
                           index + 1, actual, w, h);
        return BBC_SCENARIO_EXEC_FAIL;
    }
    if (strncmp(want + 5, actual, 16) != 0)
    {
        char expected[17];

        (void)memcpy(expected, want + 5, 16);
        expected[16] = '\0';
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (expect_frame): hash %s, expected "
                           "%s (%lux%lu)",
                           index + 1, actual, expected, w, h);
        return BBC_SCENARIO_EXEC_FAIL;
    }
    return BBC_SCENARIO_EXEC_PASS;
}

/* Whether band b of the frame, one of rows equal bands, is a copy of one of
 * the bands of the picture before it: the same one, or one up to SCROLL_MAX
 * lines further down. The line was either left alone or scrolled up. */
#define SCROLL_MAX 8u

static int band_is_scrolled(const bbc_frame_t *now, const bbc_frame_t *then,
                            unsigned rows, unsigned b)
{
    size_t band = (size_t)(now->height / rows) * now->width;

    for (unsigned k = 0; k <= SCROLL_MAX && b + k < rows; k++)
    {
        if (memcmp(now->pixels + b * band, then->pixels + (b + k) * band,
                   band) == 0)
        {
            return 1;
        }
    }
    return 0;
}

/* Run fields one at a time, drawing each into a frame kept between fields,
 * as the display does, and into a fresh frame. The two must match, pixel for
 * pixel, in every field. With a row count, the picture is also split into
 * that many text rows, and every row but the last few must be a row of the
 * picture before, kept or scrolled up: a row part typed when the picture was
 * drawn fails it. A start address read between its two bytes shows the
 * picture a few columns out, as the 6845 does, so one field in a hundred may
 * fail the test. */
static bbc_scenario_exec_result_t step_run_fields_drawn(
    acorn_machine_t *machine, const bbc_scenario_step_t *step, size_t index,
    uint64_t *cycles_used, uint64_t timeout_cycles, char *detail,
    size_t detail_cap)
{
    static bbc_frame_t kept;
    static bbc_frame_t fresh;
    static bbc_frame_t before;
    unsigned torn = 0;
    uint64_t field = acorn_machine_field_cycles(machine);

    if (*cycles_used + step->count * field > timeout_cycles)
    {
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (%s): timeout", index + 1, step->command);
        return BBC_SCENARIO_EXEC_FAIL;
    }
    (void)memset(&kept, 0, sizeof kept);
    for (unsigned long n = 0; n < step->count; n++)
    {
        acorn_machine_run_cycles(machine, field);
        *cycles_used += field;
        (void)memset(&fresh, 0, offsetof(bbc_frame_t, pixels));
        (void)memcpy(&before, &kept, sizeof kept);
        acorn_machine_render(machine, &kept);
        acorn_machine_render(machine, &fresh);
        if (kept.width != fresh.width || kept.height != fresh.height)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (%s): field %lu is %ux%u, fresh %ux%u",
                               index + 1, step->command, n, kept.width,
                               kept.height, fresh.width, fresh.height);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        if (step->count2 != 0u && n != 0 && before.width == fresh.width &&
            fresh.height % step->count2 == 0u)
        {
            for (unsigned b = 0; b + SCROLL_MAX < step->count2; b++)
            {
                if (!band_is_scrolled(&fresh, &before, step->count2, b))
                {
                    if (++torn > step->count / 100u)
                    {
                        (void)bbc_snprintf(detail, detail_cap,
                                           "step %zu (%s): field %lu text "
                                           "row %u is not a row of the field "
                                           "before",
                                           index + 1, step->command, n, b);
                        return BBC_SCENARIO_EXEC_FAIL;
                    }
                    break;
                }
            }
        }
        for (unsigned y = 0; y < fresh.height; y++)
        {
            if (memcmp(kept.pixels + (size_t)y * kept.width,
                       fresh.pixels + (size_t)y * fresh.width,
                       fresh.width) != 0)
            {
                (void)bbc_snprintf(detail, detail_cap,
                                   "step %zu (%s): field %lu row %u differs",
                                   index + 1, step->command, n, y);
                return BBC_SCENARIO_EXEC_FAIL;
            }
            if (n != 0 && (before.width != fresh.width ||
                           memcmp(before.pixels + (size_t)y * before.width,
                                  fresh.pixels + (size_t)y * fresh.width,
                                  fresh.width) != 0) &&
                !bbc_frame_row_changed_since(&kept, y, before.serial))
            {
                (void)bbc_snprintf(detail, detail_cap,
                                   "step %zu (%s): field %lu row %u changed "
                                   "but not stamped",
                                   index + 1, step->command, n, y);
                return BBC_SCENARIO_EXEC_FAIL;
            }
        }
    }
    return BBC_SCENARIO_EXEC_PASS;
}

static bbc_scenario_exec_result_t step_expect_audio(
    acorn_machine_t *machine, const bbc_scenario_step_t *step, size_t index,
    char *detail, size_t detail_cap)
{
    size_t n = take_mono(machine);
    const int16_t *w = audio_samples;
    int64_t sum = 0;
    uint64_t square = 0;
    long lowest = 0;
    long highest = 0;
    long rms;
    long freq = 0;
    long first = -1;
    long last = -1;
    long crossings = 0;
    long mean;
    const char *p = step->text;

    if (n > AUDIO_WINDOW)
    {
        w += n - AUDIO_WINDOW;
        n = AUDIO_WINDOW;
    }
    if (n < 960u)
    {
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (expect_audio): only %zu samples; run "
                           "at least a field first",
                           index + 1, n);
        return BBC_SCENARIO_EXEC_FAIL;
    }
    lowest = highest = w[0];
    for (size_t i = 0; i < n; i++)
    {
        sum += w[i];
        lowest = w[i] < lowest ? w[i] : lowest;
        highest = w[i] > highest ? w[i] : highest;
    }
    mean = (long)(sum / (int64_t)n);
    for (size_t i = 0; i < n; i++)
    {
        long x = w[i] - mean;

        square += (uint64_t)(x * x);
        if (i > 0 && w[i - 1] - mean < 0 && x >= 0)
        {
            if (first < 0)
            {
                first = (long)i;
            }
            last = (long)i;
            crossings++;
        }
    }
    rms = (long)isqrt(square / n);
    if (crossings > 1)
    {
        freq = (crossings - 1) * 48000L / (last - first);
    }
    while (*p != '\0')
    {
        char key[8];
        size_t k = 0;
        long lo;
        long hi;
        long got;

        while (*p == ' ' || *p == '\t')
        {
            p++;
        }
        if (*p == '\0')
        {
            break;
        }
        while (*p != '=' && *p != '\0' && k + 1u < sizeof(key))
        {
            key[k++] = *p++;
        }
        key[k] = '\0';
        if (*p == '=')
        {
            p++;
        }
        if (strcmp(key, "hash") == 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_audio): audio hashes are "
                               "not supported yet",
                               index + 1);
            return BBC_SCENARIO_EXEC_UNSUPPORTED;
        }
        if (parse_long(&p, &lo) != 0 || p[0] != '.' || p[1] != '.')
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_audio): bad range for %s",
                               index + 1, key);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        p += 2;
        if (parse_long(&p, &hi) != 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_audio): bad range for %s",
                               index + 1, key);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        got = strcmp(key, "rms") == 0   ? rms
              : strcmp(key, "min") == 0 ? lowest
              : strcmp(key, "max") == 0 ? highest
                                        : freq;
        if (got < lo || got > hi)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_audio): %s=%ld outside "
                               "%ld..%ld (rms=%ld freq=%ld min=%ld max=%ld)",
                               index + 1, key, got, lo, hi, rms, freq,
                               lowest, highest);
            return BBC_SCENARIO_EXEC_FAIL;
        }
    }
    return BBC_SCENARIO_EXEC_PASS;
}

static bbc_scenario_exec_result_t insert_floppy(
    acorn_machine_t *machine, const bbc_scenario_step_t *step, size_t index,
    bbc_scenario_asset_path_fn asset_path, void *asset_user, char *detail,
    size_t detail_cap)
{
    char path[768];
    uint8_t *file;
    uint8_t *disc;
    size_t size = 0;
    size_t full;
    int drive = (int)step->count;
    int sides;
    bbc_disc_layout_t layout;

    if (drive > 1)
    {
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (insert floppy): only drives 0 and 1 "
                           "are emulated",
                           index + 1);
        return BBC_SCENARIO_EXEC_UNSUPPORTED;
    }
    if (asset_path == NULL ||
        asset_path(asset_user, step->name, path, sizeof(path)) != 0)
    {
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (insert floppy): cannot resolve %s",
                           index + 1, step->name);
        return BBC_SCENARIO_EXEC_FAIL;
    }
    file = read_asset_file(path, &size);
    if (bbc_config_disc_kind(path, &layout, &sides) != 0)
    {
        layout = BBC_DISC_DFS;
        sides = 1;
    }
    full = bbc_config_disc_size(layout, sides);
    disc = file != NULL ? calloc(1, size > full ? size : full) : NULL;
    if (disc == NULL)
    {
        free(file);
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (insert floppy): cannot read %s",
                           index + 1, step->name);
        return BBC_SCENARIO_EXEC_FAIL;
    }
    memcpy(disc, file, size);
    free(file);
    acorn_machine_eject_disc(machine, drive);
    free(scenario_discs[drive]);
    scenario_discs[drive] = disc;
    if (acorn_machine_insert_disc(machine, drive, disc,
                                size > full ? size : full, sides, layout,
                                step->count2 == 0u) != 0)
    {
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (insert floppy): this model cannot "
                           "read %s",
                           index + 1, step->name);
        return BBC_SCENARIO_EXEC_UNSUPPORTED;
    }
    return BBC_SCENARIO_EXEC_PASS;
}

/* Put a copy of the MMB asset on the user port. The asset file is only
 * read, so it stays as it was. */
static bbc_scenario_exec_result_t insert_mmc(
    acorn_machine_t *machine, const bbc_scenario_step_t *step, size_t index,
    bbc_scenario_asset_path_fn asset_path, void *asset_user, char *detail,
    size_t detail_cap)
{
    char path[768];
    uint8_t *image;
    size_t size = 0;
    mmc_backing_t backing;

    if (asset_path == NULL ||
        asset_path(asset_user, step->name, path, sizeof(path)) != 0)
    {
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (insert mmc): cannot resolve %s",
                           index + 1, step->name);
        return BBC_SCENARIO_EXEC_FAIL;
    }
    image = read_asset_file(path, &size);
    if (image == NULL)
    {
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (insert mmc): cannot read %s",
                           index + 1, step->name);
        return BBC_SCENARIO_EXEC_FAIL;
    }
    acorn_machine_detach_mmb(machine);
    free(scenario_mmb);
    scenario_mmb = image;
    memset(&backing, 0, sizeof(backing));
    backing.read = mmb_read;
    backing.write = mmb_write;
    backing.size = size;
    if (acorn_machine_attach_mmb(machine, &backing, 1) != 0)
    {
        free(scenario_mmb);
        scenario_mmb = NULL;
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (insert mmc): %s is not a usable MMB "
                           "size",
                           index + 1, step->name);
        return BBC_SCENARIO_EXEC_FAIL;
    }
    return BBC_SCENARIO_EXEC_PASS;
}

static int load_slots_entry(acorn_machine_t *machine, const char *range_text,
                            size_t range_len, const char *spec,
                            bbc_scenario_asset_path_fn asset_path,
                            void *asset_user, char *detail, size_t detail_cap)
{
    char range[16];
    char name[BBC_SCENARIO_ASSET_NAME_MAX];
    int start = 0;
    int end = 0;
    int sideways_ram = 0;
    bbc_carrier_type_t carrier = BBC_CARRIER_NONE;
    const char *dash;

    if (range_len >= sizeof(range))
    {
        set_detail(detail, detail_cap, "profile slot range is too long");
        return -1;
    }
    memcpy(range, range_text, range_len);
    range[range_len] = '\0';
    dash = strchr(range, '-');
    if (dash != NULL)
    {
        start = atoi(range);
        end = atoi(dash + 1);
    }
    else
    {
        start = atoi(range);
        end = start;
    }
    if (start < 0 || end < start || end >= BBC_MACHINE_SLOT_COUNT)
    {
        set_detail(detail, detail_cap, "profile slot range is invalid");
        return -1;
    }
    if (strcmp(spec, "ram") == 0)
    {
        for (int slot = start; slot <= end; slot++)
        {
            acorn_machine_set_slot_ram(machine, slot);
        }
        return 0;
    }
    if (strncmp(spec, "ram:", 4) == 0)
    {
        sideways_ram = 1;
        spec += 4;
    }
    else if (strncmp(spec, "carrier:", 8) == 0)
    {
        /* carrier:<type>:<asset> */
        const char *colon = strchr(spec + 8, ':');
        char id[16];

        if (colon == NULL || (size_t)(colon - (spec + 8)) >= sizeof(id))
        {
            set_detail(detail, detail_cap, "profile carrier needs type:asset");
            return -1;
        }
        memcpy(id, spec + 8, (size_t)(colon - (spec + 8)));
        id[colon - (spec + 8)] = '\0';
        carrier = bbc_carrier_from_id(id);
        if (carrier == BBC_CARRIER_NONE || start != end)
        {
            set_detail(detail, detail_cap, "profile carrier type or slot is invalid");
            return -1;
        }
        spec = colon + 1;
    }
    if (strlen(spec) >= sizeof(name))
    {
        set_detail(detail, detail_cap, "profile asset name is too long");
        return -1;
    }
    strcpy(name, spec);
    {
        char path[768];
        uint8_t *data;
        size_t size = 0;
        int slots = end - start + 1;

        if (asset_path == NULL ||
            asset_path(asset_user, name, path, sizeof(path)) != 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "cannot resolve asset: %s", name);
            return -1;
        }
        data = read_asset_file(path, &size);
        if (data == NULL)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "cannot read asset: %s", name);
            return -1;
        }
        if (carrier != BBC_CARRIER_NONE)
        {
            if (acorn_machine_set_slot_carrier(machine, start, carrier, data,
                                               size) != 0)
            {
                free(data);
                set_detail(detail, detail_cap, "cannot fit carrier image");
                return -1;
            }
        }
        else if ((size == BBC_MACHINE_ROM_SIZE || size == BBC_MACHINE_ROM_SIZE / 2u) &&
            slots == 1)
        {
            if (acorn_machine_set_slot_rom(machine, start, data, size) != 0)
            {
                free(data);
                set_detail(detail, detail_cap, "cannot load ROM image");
                return -1;
            }
        }
        else if (size == (size_t)slots * BBC_MACHINE_ROM_SIZE)
        {
            for (int i = 0; i < slots; i++)
            {
                if (acorn_machine_set_slot_rom(
                        machine, start + i,
                        data + (size_t)i * BBC_MACHINE_ROM_SIZE,
                        BBC_MACHINE_ROM_SIZE) != 0)
                {
                    free(data);
                    set_detail(detail, detail_cap, "cannot load ROM image");
                    return -1;
                }
            }
        }
        else
        {
            free(data);
            (void)bbc_snprintf(detail, detail_cap,
                               "asset size does not fit slot range: %s", name);
            return -1;
        }
        if (sideways_ram != 0)
        {
            /* The image goes in as the contents of sideways RAM. */
            for (int i = 0; i < slots; i++)
            {
                uint8_t bank[BBC_MACHINE_ROM_SIZE];

                memset(bank, 0xFF, sizeof(bank));
                memcpy(bank, size == BBC_MACHINE_ROM_SIZE / 2u ? data
                                 : data + (size_t)i * BBC_MACHINE_ROM_SIZE,
                       size == BBC_MACHINE_ROM_SIZE / 2u
                           ? size
                           : BBC_MACHINE_ROM_SIZE);
                acorn_machine_set_slot_ram(machine, start + i);
                acorn_machine_set_slot_nv(machine, start + i, 1);
                (void)acorn_machine_poke(machine, ACORN_SPACE_ROM, start + i,
                                         0, bank, sizeof(bank));
            }
        }
        free(data);
    }
    return 0;
}

/* Boards and cartridges named by the profile, fitted after its other keys. */
typedef struct
{
    bbc_config_t config;
    int used;
    int nboards;
    bbc_scenario_asset_path_fn asset_path;
    void *asset_user;
    char *detail;
    size_t detail_cap;
    int failed;
} profile_hw_t;

static uint8_t *hw_read(void *context, const char *name, size_t *size)
{
    profile_hw_t *hw = context;
    char path[768];

    if (strcmp(name, BBC_CONFIG_ELK_ADFS_ROM) == 0)
    {
        name = "electron_adfs_rom";
    }
    if (hw->asset_path == NULL ||
        hw->asset_path(hw->asset_user, name, path, sizeof(path)) != 0)
    {
        return NULL;
    }
    return read_asset_file(path, size);
}

static void hw_note(void *context, const char *text)
{
    profile_hw_t *hw = context;

    if (hw->failed == 0)
    {
        hw->failed = 1;
        (void)bbc_snprintf(hw->detail, hw->detail_cap, "profile: %s", text);
    }
}

/* id[:wp][:asset] into a board entry. */
static int hw_entry(bbc_config_board_t *b, char *spec, int allow_rom)
{
    char *colon;

    memset(b, 0, sizeof(*b));
    colon = strchr(spec, ':');
    if (colon != NULL)
    {
        *colon++ = '\0';
    }
    if (strlen(spec) >= sizeof(b->id))
    {
        return -1;
    }
    strcpy(b->id, spec);
    while (colon != NULL)
    {
        char *next = strchr(colon, ':');

        if (next != NULL)
        {
            *next++ = '\0';
        }
        if (strcmp(colon, "wp") == 0)
        {
            b->wp = 1;
        }
        else if (allow_rom != 0 && strlen(colon) < sizeof(b->rom))
        {
            strcpy(b->rom, colon);
        }
        else
        {
            return -1;
        }
        colon = next;
    }
    return 0;
}

static int hw_boards(profile_hw_t *hw, char *list)
{
    bbc_config_model_t *m = &hw->config.model[hw->config.machine];

    while (*list != '\0')
    {
        char *comma = strchr(list, ',');

        if (comma != NULL)
        {
            *comma++ = '\0';
        }
        if (hw->nboards >= BBC_BOARD_MAX ||
            hw_entry(&m->fitted[hw->nboards++], list, 0) != 0)
        {
            return -1;
        }
        if (comma == NULL)
        {
            break;
        }
        list = comma;
    }
    return 0;
}

static bbc_scenario_exec_result_t configure_profile(
    acorn_machine_t *machine, const bbc_scenario_t *scenario,
    bbc_scenario_asset_path_fn asset_path, void *asset_user, char *detail,
    size_t detail_cap)
{
    char work[BBC_SCENARIO_PROFILE_MAX];
    char *p;
    char mode[64];
    int have_language = 0;
    int language = 0;
    int fit_plus3 = 0;
    static profile_hw_t hw;

    memset(&hw, 0, sizeof(hw));
    bbc_config_defaults(&hw.config);
    hw.config.machine = acorn_machine_bbc(machine) != NULL
                            ? bbc_machine_model(acorn_machine_bbc(machine))
                            : BBC_MODEL_ELECTRON;
    hw.asset_path = asset_path;
    hw.asset_user = asset_user;
    hw.detail = detail;
    hw.detail_cap = detail_cap;
    mode[0] = '\0';
    strcpy(work, scenario->has_profile ? scenario->profile : "");
    p = work;
    while (*p != '\0')
    {
        char *token;
        char *equals;

        while (*p == ' ' || *p == '\t')
        {
            p++;
        }
        if (*p == '\0')
        {
            break;
        }
        token = p;
        while (*p != '\0' && *p != ' ' && *p != '\t')
        {
            p++;
        }
        if (*p != '\0')
        {
            *p++ = '\0';
        }
        equals = strchr(token, '=');
        if (equals == NULL)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "invalid profile token: %s", token);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        *equals++ = '\0';
        if (strcmp(token, "slots") == 0)
        {
            char *item = equals;
            while (*item != '\0')
            {
                char *comma = strchr(item, ',');
                char *colon;
                char *slot_text;
                size_t slot_len;
                char *spec;

                if (comma != NULL)
                {
                    *comma = '\0';
                }
                colon = strchr(item, ':');
                if (colon == NULL)
                {
                    set_detail(detail, detail_cap,
                               "profile slots entry needs slot:value");
                    return BBC_SCENARIO_EXEC_FAIL;
                }
                *colon = '\0';
                slot_text = item;
                slot_len = strlen(slot_text);
                spec = colon + 1;
                if (load_slots_entry(machine, slot_text, slot_len, spec,
                                     asset_path, asset_user, detail,
                                     detail_cap) != 0)
                {
                    return BBC_SCENARIO_EXEC_FAIL;
                }
                if (comma == NULL)
                {
                    break;
                }
                item = comma + 1;
            }
        }
        else if (strcmp(token, "expansions") == 0)
        {
            unsigned flags = 0;

            if (strstr(equals, "plus1") != NULL)
            {
                flags |= ELK_EXP_PLUS1;
            }
            if (strstr(equals, "plus3") != NULL)
            {
                flags |= ELK_EXP_PLUS3;
            }
            if (strstr(equals, "ap5") != NULL)
            {
                flags |= ELK_EXP_AP5;
            }
            if (strstr(equals, "firstbyte") != NULL)
            {
                flags |= ELK_EXP_FIRSTBYTE;
            }
            acorn_machine_set_expansions(machine, flags);
            hw.config.model[hw.config.machine].expansions = flags;
        }
        else if (strcmp(token, "tube") == 0)
        {
            /* tube=ID:ASSET[:internal] */
            char *asset = strchr(equals, ':');
            char *kind;
            const tube_cpu_def_t *def;
            tube_t *tube;
            char path[768];
            uint8_t *rom;
            size_t size = 0;
            int rc;

            if (asset == NULL)
            {
                set_detail(detail, detail_cap,
                           "profile tube needs id:asset");
                return BBC_SCENARIO_EXEC_FAIL;
            }
            *asset++ = '\0';
            kind = strchr(asset, ':');
            if (kind != NULL)
            {
                *kind++ = '\0';
            }
            def = tube_cpu_find(equals);
            if (def == NULL || asset_path == NULL ||
                asset_path(asset_user, asset, path, sizeof(path)) != 0 ||
                (rom = read_asset_file(path, &size)) == NULL)
            {
                set_detail(detail, detail_cap,
                           "profile tube: unknown CPU or missing ROM");
                return BBC_SCENARIO_EXEC_FAIL;
            }
            if (acorn_machine_kind(machine) == ACORN_ELECTRON &&
                tube_cpu_patch_for_electron(def, rom, size) != 0)
            {
                free(rom);
                set_detail(detail, detail_cap,
                           "profile tube: client ROM not known for the Electron");
                return BBC_SCENARIO_EXEC_FAIL;
            }
            tube = tube_create(def, NULL, TUBE_RUN_SAME);
            rc = tube != NULL ? tube_load_rom(tube, rom, size) : -1;
            free(rom);
            if (rc != 0)
            {
                tube_destroy(tube);
                set_detail(detail, detail_cap,
                           "profile tube: cannot load the ROM");
                return BBC_SCENARIO_EXEC_FAIL;
            }
            acorn_machine_set_tube(machine, tube,
                                   kind != NULL &&
                                       strcmp(kind, "internal") == 0);
        }
        else if (strcmp(token, "scsi") == 0)
        {
            bus1m_t *bus = bus1m_create(BUS1M_WIDE);
            bus_scsi_t *scsi = bus_scsi_create();
            bus1m_device_t dev;
            scsi_pattern_t *img = scsi_pattern_create((unsigned)atoi(equals));

            if (bus == NULL || scsi == NULL || img == NULL ||
                bus_scsi_attach(scsi, 0, &img->backing, NULL, 0, 1) != 0)
            {
                bus1m_destroy(bus);
                bus_scsi_destroy(scsi);
                if (img != NULL && img->backing.close != NULL)
                {
                    img->backing.close(img);
                }
                set_detail(detail, detail_cap, "profile scsi: 1 to 4096 sectors");
                return BBC_SCENARIO_EXEC_FAIL;
            }
            bus_scsi_device(scsi, &dev);
            if (bus1m_add(bus, &dev) < 0 || acorn_machine_set_bus(machine, bus) != 0)
            {
                scenario_scsi = NULL;
                bus1m_destroy(bus);
                set_detail(detail, detail_cap, "profile scsi: cannot fit the bus");
                return BBC_SCENARIO_EXEC_FAIL;
            }
            scenario_scsi = scsi;
        }
        else if (strcmp(token, "music5000") == 0)
        {
            bus1m_t *bus = bus1m_create(BUS1M_WIDE);
            bus_music5000_t *synth = bus_music5000_create(5);
            bus1m_device_t dev;

            if (bus == NULL || synth == NULL)
            {
                bus1m_destroy(bus);
                bus_music5000_destroy(synth);
                set_detail(detail, detail_cap, "profile music5000: no memory");
                return BBC_SCENARIO_EXEC_FAIL;
            }
            bus_music5000_device(synth, &dev);
            if (bus1m_add(bus, &dev) < 0 || acorn_machine_set_bus(machine, bus) != 0)
            {
                bus1m_destroy(bus);
                set_detail(detail, detail_cap,
                           "profile music5000: cannot fit the bus");
                return BBC_SCENARIO_EXEC_FAIL;
            }
        }
        else if (strcmp(token, "user_port") == 0)
        {
            int fit = strcmp(equals, "amx_mouse") == 0;

            if (!fit && strcmp(equals, "none") != 0)
            {
                set_detail(detail, detail_cap,
                           "profile user_port: none or amx_mouse");
                return BBC_SCENARIO_EXEC_FAIL;
            }
            if (acorn_machine_set_mouse(machine, fit) != 0)
            {
                set_detail(detail, detail_cap,
                           "profile user_port: no free user port");
                return BBC_SCENARIO_EXEC_FAIL;
            }
        }
        else if (strcmp(token, "beebsid") == 0)
        {
            bus1m_t *bus = bus1m_create(BUS1M_WIDE);
            bus_beebsid_t *sid = bus_beebsid_create();
            bus1m_device_t dev;

            if (bus == NULL || sid == NULL)
            {
                bus1m_destroy(bus);
                bus_beebsid_destroy(sid);
                set_detail(detail, detail_cap, "profile beebsid: no memory");
                return BBC_SCENARIO_EXEC_FAIL;
            }
            bus_beebsid_device(sid, &dev);
            if (bus1m_add(bus, &dev) < 0 || acorn_machine_set_bus(machine, bus) != 0)
            {
                bus1m_destroy(bus);
                set_detail(detail, detail_cap,
                           "profile beebsid: cannot fit the bus");
                return BBC_SCENARIO_EXEC_FAIL;
            }
        }
        else if (strcmp(token, "jim") == 0)
        {
            bus1m_t *bus = bus1m_create(BUS1M_WIDE);
            bus_jim_t *jim = bus_jim_create((unsigned)atoi(equals));
            bus1m_device_t dev;

            if (bus == NULL || jim == NULL)
            {
                bus1m_destroy(bus);
                bus_jim_destroy(jim);
                set_detail(detail, detail_cap, "profile jim: 1 to 16 MB");
                return BBC_SCENARIO_EXEC_FAIL;
            }
            bus_jim_device(jim, &dev);
            if (bus1m_add(bus, &dev) < 0 || acorn_machine_set_bus(machine, bus) != 0)
            {
                bus1m_destroy(bus);
                set_detail(detail, detail_cap, "profile jim: cannot fit the bus");
                return BBC_SCENARIO_EXEC_FAIL;
            }
        }
        else if (strcmp(token, "abr") == 0)
        {
            int base = atoi(equals);

            if (base != 0 && base != 2)
            {
                set_detail(detail, detail_cap,
                           "profile abr must be 0 or 2");
                return BBC_SCENARIO_EXEC_FAIL;
            }
            acorn_machine_set_slot_ram(machine, base);
            acorn_machine_set_slot_ram(machine, base + 1);
            acorn_machine_set_abr(machine, base == 2 ? 0 : 1, base);
        }
        else if (strcmp(token, "overclock") == 0)
        {
            unsigned ratio = strcmp(equals, "max") == 0
                                 ? 8u
                                 : (unsigned)atoi(equals);

            if (ratio < 1u || ratio > 64u || (ratio & (ratio - 1u)) != 0u)
            {
                set_detail(detail, detail_cap,
                           "profile overclock is 1, 2, 4, 8, 16, 32, 64 or max");
                return BBC_SCENARIO_EXEC_FAIL;
            }
            acorn_machine_set_overclock(machine, ratio);
        }
        else if (strcmp(token, "board") == 0)
        {
            if (strcmp(equals, "mrb-normal") == 0)
            {
                acorn_machine_set_board(machine, ELK_BOARD_MRB, 0);
            }
            else if (strcmp(equals, "mrb-turbo") == 0)
            {
                acorn_machine_set_board(machine, ELK_BOARD_MRB, 1);
            }
            else if (strcmp(equals, "mrb-64k") == 0)
            {
                acorn_machine_set_board(machine, ELK_BOARD_MRB, 2);
            }
            else if (strcmp(equals, "ostc") == 0)
            {
                acorn_machine_set_board(machine, ELK_BOARD_OSTC, 1);
            }
            else
            {
                set_detail(detail, detail_cap, "profile board is invalid");
                return BBC_SCENARIO_EXEC_FAIL;
            }
        }
        else if (strcmp(token, "language") == 0)
        {
            language = atoi(equals);
            if (language < 0 || language >= BBC_MACHINE_SLOT_COUNT)
            {
                set_detail(detail, detail_cap,
                           "profile language slot is invalid");
                return BBC_SCENARIO_EXEC_FAIL;
            }
            have_language = 1;
        }
        else if (strcmp(token, "ram") == 0)
        {
            acorn_machine_set_ram_kb(machine, atoi(equals));
            hw.config.model[hw.config.machine].ram_kb = atoi(equals);
        }
        else if (strcmp(token, "boards") == 0 ||
                 strcmp(token, "cart1") == 0 || strcmp(token, "cart2") == 0)
        {
            bbc_config_model_t *m = &hw.config.model[hw.config.machine];

            hw.used = 1;
            if (token[0] == 'b' ? hw_boards(&hw, equals) != 0
                                : hw_entry(&m->cart[token[4] - '1'], equals,
                                           1) != 0)
            {
                (void)bbc_snprintf(detail, detail_cap,
                                   "profile %s entry is invalid", token);
                return BBC_SCENARIO_EXEC_FAIL;
            }
        }
        else if (strcmp(token, "plus3_rom") == 0)
        {
            /* The ROM the Plus 3 brings when no slot holds an ADFS. */
            fit_plus3 = 1;
        }
        else if (strcmp(token, "mode") == 0)
        {
            (void)bbc_snprintf(mode, sizeof(mode), "%s", equals);
        }
        else
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "unsupported profile key: %s", token);
            return BBC_SCENARIO_EXEC_FAIL;
        }
    }
    if (have_language == 0 && acorn_machine_has_system_rom(machine) == 0)
    {
        set_detail(detail, detail_cap,
                   "scenario profile has no language entry");
        return BBC_SCENARIO_EXEC_FAIL;
    }
    if (hw.used != 0)
    {
        bbc_config_io_t io = {&hw, hw_read, hw_note, NULL, 0, 0, NULL, NULL, 0};

        bbc_config_build_hardware(&hw.config, machine, &io);
        if (hw.failed != 0)
        {
            return BBC_SCENARIO_EXEC_FAIL;
        }
    }
    if (fit_plus3 != 0)
    {
        bbc_config_io_t io = {&hw, hw_read, hw_note, NULL, 0, 0, NULL, NULL, 0};

        bbc_config_fit_plus3_rom(&hw.config.model[hw.config.machine], machine,
                                 &io, 0);
        if (hw.failed != 0)
        {
            return BBC_SCENARIO_EXEC_FAIL;
        }
    }
    if (have_language != 0 && acorn_machine_bbc(machine) != NULL)
    {
        bbc_machine_set_language_slot(acorn_machine_bbc(machine), language);
    }
    if (mode[0] != '\0' && acorn_machine_bbc(machine) != NULL)
    {
        bbc_machine_set_mode(acorn_machine_bbc(machine), mode);
    }
    return BBC_SCENARIO_EXEC_PASS;
}

static int step_expect_mem(const acorn_machine_t *machine,
                           const bbc_scenario_step_t *step)
{
    const char *addr_text = strstr(step->arg, "addr=");
    unsigned long addr;

    if (addr_text == NULL)
    {
        return 0;
    }
    addr = strtoul(addr_text + 5, NULL, 0);
    if (addr > 0xFFFFul)
    {
        return 0;
    }
    if (step->has_text != 0)
    {
        size_t len = strlen(step->text);
        for (size_t i = 0; i < len; i++)
        {
            if (acorn_machine_peek_memory(machine,
                                        (uint16_t)(addr + i)) !=
                (uint8_t)step->text[i])
            {
                return 0;
            }
        }
        return 1;
    }
    {
        const char *bytes_text = strstr(step->arg, "bytes=");
        const char *p;
        unsigned long expected_addr = addr;

        if (bytes_text == NULL)
        {
            return 0;
        }
        p = bytes_text + 6;
        while (*p != '\0')
        {
            char *end = NULL;
            unsigned long value;
            while (*p == ' ' || *p == ',')
            {
                p++;
            }
            if (*p == '\0')
            {
                break;
            }
            value = strtoul(p, &end, 0);
            if (end == p || value > 0xFFul)
            {
                return 0;
            }
            if (acorn_machine_peek_memory(machine,
                                        (uint16_t)expected_addr) !=
                (uint8_t)value)
            {
                return 0;
            }
            expected_addr++;
            p = end;
        }
        return 1;
    }
}

/* Run until the keys queued by a type, press or release step have all been
 * delivered, so the next step sees the machine after the typing. */
static bbc_scenario_exec_result_t finish_keys(
    acorn_machine_t *machine, size_t index, uint64_t *cycles_used,
    uint64_t timeout_cycles, char *detail, size_t detail_cap)
{
    while (acorn_machine_keys_pending(machine) != 0)
    {
        if (*cycles_used >= timeout_cycles)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu: timeout while typing", index + 1);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        acorn_machine_run_cycles(machine, 128u);
        *cycles_used += 128u;
    }
    return BBC_SCENARIO_EXEC_PASS;
}

/* The screen text on one line: a space for each run of blanks, " | "
 * between rows. */
static void screen_summary(const acorn_machine_t *machine, char *visible,
                           size_t cap)
{
    char snapshot[SNAPSHOT_SIZE];
    size_t out = 0;

    acorn_machine_text_snapshot(machine, snapshot, sizeof(snapshot));
    for (size_t i = 0; snapshot[i] != '\0'; i++)
    {
        char c = snapshot[i];

        if (c == '\n' || c == '\r')
        {
            while (out > 0 && visible[out - 1] == ' ')
            {
                out--;
            }
            if (out > 0 && visible[out - 1] != '|' && out + 3 < cap)
            {
                memcpy(&visible[out], " | ", 3);
                out += 3;
            }
        }
        else if (c != ' ' || (out > 0 && visible[out - 1] != ' '))
        {
            if (out + 1 < cap)
            {
                visible[out++] = c;
            }
        }
    }
    visible[out] = '\0';
}

/* One line of output for the compatibility sweep: where the run is, a hash of
 * the picture, the program counter, whether the CPU has jammed and the screen
 * text. */
static void step_probe(acorn_machine_t *machine, uint64_t cycles_used)
{
    static bbc_frame_t frame;
    char visible[SNAPSHOT_SIZE];
    char line[SNAPSHOT_SIZE + 112];
    uint8_t fdc_cmd = 0;
    unsigned fdc_count;
    int len;

    acorn_machine_render(machine, &frame);
    screen_summary(machine, visible, sizeof(visible));
    fdc_count = acorn_machine_fdc_unhandled(machine, &fdc_cmd);
    len = bbc_snprintf(line, sizeof(line),
                       "probe fields=%llu hash=%016llx pc=%04x jam=%d "
                       "fdc=%u:%02x text=%s\n",
                       (unsigned long long)(cycles_used /
                                            acorn_machine_field_cycles(machine)),
                       (unsigned long long)frame_fnv(&frame, 0, 0, frame.width,
                                                     frame.height),
                       (unsigned)acorn_machine_pc(machine),
                       acorn_machine_jammed(machine), fdc_count,
                       (unsigned)fdc_cmd, visible);
    if (len > 0)
    {
        bbc_platform_current()->write(line, (size_t)len);
    }
}

static bbc_scenario_exec_result_t run_step(
    acorn_machine_t *machine, const bbc_scenario_step_t *step, size_t index,
    const bbc_scenario_t *scenario, uint64_t *cycles_used,
    bbc_scenario_asset_path_fn asset_path, void *asset_user, char *detail,
    size_t detail_cap)
{
    uint64_t timeout_cycles = (uint64_t)scenario->timeout_fields *
                              acorn_machine_field_cycles(machine);

    switch (step->kind)
    {
    case BBC_SCENARIO_STEP_SERIAL_LINE:
    case BBC_SCENARIO_STEP_SERIAL_RX:
    case BBC_SCENARIO_STEP_PRINTER_ACK:
    case BBC_SCENARIO_STEP_VIA_PIN:
    case BBC_SCENARIO_STEP_EXPECT_SERIAL_TX:
        if (acorn_machine_bbc(machine) == NULL)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (%s): not supported on this machine",
                               index + 1, step->command);
            return BBC_SCENARIO_EXEC_UNSUPPORTED;
        }
        break;
    default:
        break;
    }
    switch (step->kind)
    {
    case BBC_SCENARIO_STEP_STICK:
    {
        joy_stick_t stick;

        stick.x = (int16_t)step->value1;
        stick.y = (int16_t)step->value2;
        stick.buttons = (uint8_t)step->count2;
        acorn_machine_set_stick(machine, (int)step->count, &stick);
        return BBC_SCENARIO_EXEC_PASS;
    }

    case BBC_SCENARIO_STEP_MOUSE_MOVE:
    case BBC_SCENARIO_STEP_MOUSE_BUTTON:
        if (!acorn_machine_has_mouse(machine))
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (%s): no mouse on the user port",
                               index + 1, step->command);
            return BBC_SCENARIO_EXEC_UNSUPPORTED;
        }
        if (step->kind == BBC_SCENARIO_STEP_MOUSE_MOVE)
        {
            (void)acorn_machine_mouse_move(machine, (int)step->value1,
                                           (int)step->value2);
        }
        else
        {
            unsigned held = acorn_machine_mouse_held(machine);
            unsigned bit = step->name[0] == 'L'   ? 1u
                           : step->name[0] == 'M' ? 2u
                                                  : 4u;

            held = strcmp(step->option, "down") == 0 ? (held | bit)
                                                      : (held & ~bit);
            (void)acorn_machine_mouse_buttons(machine, held);
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_RESET:
        if (strcmp(step->option, "cold") == 0)
        {
            acorn_machine_reset(machine, BBC_MACHINE_RESET_COLD);
        }
        else if (strcmp(step->option, "break") == 0)
        {
            acorn_machine_reset(machine, BBC_MACHINE_RESET_BREAK);
        }
        else
        {
            acorn_machine_reset(machine, BBC_MACHINE_RESET_WARM);
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_BOOT:
    case BBC_SCENARIO_STEP_BOOT_REFUSED:
    {
        int code = acorn_machine_boot(machine);

        if ((code != 0) != (step->kind == BBC_SCENARIO_STEP_BOOT_REFUSED))
        {
            (void)bbc_snprintf(detail, detail_cap, "boot %s (%s)",
                               code != 0 ? "refused" : "not refused",
                               acorn_boot_reason(code));
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;
    }

    case BBC_SCENARIO_STEP_RUN_FIELDS:
    {
        uint64_t add = (uint64_t)step->count * acorn_machine_field_cycles(machine);
        if (*cycles_used + add > timeout_cycles)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (%s): timeout after %llu fields",
                               index + 1, step->command,
                               (unsigned long long)((*cycles_used + add) /
                                                    acorn_machine_field_cycles(machine)));
            return BBC_SCENARIO_EXEC_FAIL;
        }
        acorn_machine_run_cycles(machine, add);
        *cycles_used += add;
        return BBC_SCENARIO_EXEC_PASS;
    }

    case BBC_SCENARIO_STEP_RUN_FIELDS_DRAWN:
        return step_run_fields_drawn(machine, step, index, cycles_used,
                                     timeout_cycles, detail, detail_cap);

    case BBC_SCENARIO_STEP_RUN_UNTIL_TEXT:
        while (text_snapshot_contains(machine, step->text) == 0)
        {
            uint64_t chunk;
            if (*cycles_used >= timeout_cycles)
            {
                char visible[SNAPSHOT_SIZE];

                screen_summary(machine, visible, sizeof(visible));
                (void)bbc_snprintf(detail, detail_cap,
                                   "step %zu (run_until_text): timeout after "
                                   "%llu fields waiting for \"%s\" (text: %s)",
                                   index + 1,
                                   (unsigned long long)(*cycles_used /
                                                        acorn_machine_field_cycles(machine)),
                                   step->text, visible);
                return BBC_SCENARIO_EXEC_FAIL;
            }
            chunk = timeout_cycles - *cycles_used;
            if (chunk > 128u)
            {
                chunk = 128u;
            }
            acorn_machine_run_cycles(machine, chunk);
            *cycles_used += chunk;
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_EXPECT_TEXT:
        if (text_snapshot_contains(machine, step->text) == 0)
        {
            char visible[SNAPSHOT_SIZE];

            screen_summary(machine, visible, sizeof(visible));
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_text): \"%s\" not in the "
                               "screen text (text: %s)", index + 1, step->text,
                               visible);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_INSERT_FLOPPY:
    case BBC_SCENARIO_STEP_REPLACE_FLOPPY:
        return insert_floppy(machine, step, index, asset_path, asset_user,
                             detail, detail_cap);

    case BBC_SCENARIO_STEP_INSERT_HDD:
    case BBC_SCENARIO_STEP_REPLACE_HDD:
        return insert_hdd(step, index, asset_path, asset_user, detail,
                          detail_cap);

    case BBC_SCENARIO_STEP_INSERT_MMC:
    case BBC_SCENARIO_STEP_REPLACE_MMC:
        return insert_mmc(machine, step, index, asset_path, asset_user,
                          detail, detail_cap);

    case BBC_SCENARIO_STEP_EJECT_MMC:
        acorn_machine_detach_mmb(machine);
        free(scenario_mmb);
        scenario_mmb = NULL;
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_INSERT_TAPE:
    {
        char path[768];
        if (asset_path == NULL ||
            asset_path(asset_user, step->name, path, sizeof(path)) != 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (insert tape): cannot resolve %s",
                               index + 1, step->name);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        uint8_t *tape;
        size_t tape_size = 0;
        int loaded;

        tape = read_asset_file(path, &tape_size);
        loaded = tape != NULL &&
                 acorn_machine_load_tape(machine, tape, tape_size, NULL, 0) == 0;
        free(tape);
        if (!loaded)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (insert tape): cannot read %s",
                               index + 1, step->name);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;
    }

    case BBC_SCENARIO_STEP_CAPTURE_TAPE:
        if (capture_tape(machine, step->name) != 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (capture_tape): cannot keep %s",
                               index + 1, step->name);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_CAPTURE_UEF:
        if (capture_uef(machine, step->name) != 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (capture_uef): nothing saved",
                               index + 1);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_REPLAY_TAPE:
        if (replay_tape(machine, step->name) != 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (replay_tape): no capture %s",
                               index + 1, step->name);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_SERIAL_LINE:
    {
        bbc_serial_line_t line;
        if (strcmp(step->name, "rts") == 0)
        {
            line = BBC_SERIAL_LINE_RTS;
        }
        else if (strcmp(step->name, "cts") == 0)
        {
            line = BBC_SERIAL_LINE_CTS;
        }
        else if (strcmp(step->name, "dcd") == 0)
        {
            line = BBC_SERIAL_LINE_DCD;
        }
        else
        {
            line = BBC_SERIAL_LINE_BREAK;
        }
        bbc_machine_set_serial_line(acorn_machine_bbc(machine), line,
                                    strcmp(step->option, "asserted") == 0);
        return BBC_SCENARIO_EXEC_PASS;
    }

    case BBC_SCENARIO_STEP_SERIAL_RX:
        bbc_machine_serial_rx(acorn_machine_bbc(machine), (const uint8_t *)step->text,
                              strlen(step->text));
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_PRINTER_ACK:
        bbc_machine_set_printer_ack(acorn_machine_bbc(machine),
                                    strcmp(step->option, "on") == 0);
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_VIA_PIN:
    {
        bbc_via_pin_t pin;
        if (strcmp(step->name, "cb1") == 0)
        {
            pin = BBC_VIA_PIN_CB1;
        }
        else if (strcmp(step->name, "cb2") == 0)
        {
            pin = BBC_VIA_PIN_CB2;
        }
        else if (strcmp(step->name, "ca1") == 0)
        {
            pin = BBC_VIA_PIN_CA1;
        }
        else
        {
            pin = BBC_VIA_PIN_CA2;
        }
        bbc_machine_via_pin(acorn_machine_bbc(machine), pin,
                            strcmp(step->option, "high") == 0);
        return BBC_SCENARIO_EXEC_PASS;
    }

    case BBC_SCENARIO_STEP_EXPECT_PRINTER:
    {
        size_t size = 0;
        const uint8_t *bytes = acorn_machine_printer_bytes(machine, &size);
        if (!bytes_match_pattern(bytes, size, step->text))
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_printer): \"%s\" not in "
                               "%zu captured bytes",
                               index + 1, step->text, size);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;
    }

    case BBC_SCENARIO_STEP_EXPECT_PRINTER_STROBES:
        if (acorn_machine_printer_strobes(machine) != step->count)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_printer_strobes): expected "
                               "%u, got %zu",
                               index + 1, step->count,
                               acorn_machine_printer_strobes(machine));
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_EXPECT_SERIAL_TX:
    {
        size_t size = 0;
        const uint8_t *bytes = bbc_machine_serial_tx(acorn_machine_bbc(machine), &size);
        if (!bytes_match_pattern(bytes, size, step->text))
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_serial_tx): pattern not in "
                               "%zu captured bytes",
                               index + 1, size);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;
    }

    case BBC_SCENARIO_STEP_EXPECT_CASSETTE_MOTOR:
        if (acorn_machine_cassette_motor(machine) !=
            (strcmp(step->option, "on") == 0 ? 1 : 0))
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_cassette_motor): not %s",
                               index + 1, step->option);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_PROBE:
        step_probe(machine, *cycles_used);
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_EXPECT_FRAME:
        return step_expect_frame(machine, step, index, detail, detail_cap);

    case BBC_SCENARIO_STEP_EXPECT_AUDIO:
        return step_expect_audio(machine, step, index, detail, detail_cap);

    case BBC_SCENARIO_STEP_EXPECT_MEM:
        if (!step_expect_mem(machine, step))
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (expect_mem): memory does not match",
                               index + 1);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return BBC_SCENARIO_EXEC_PASS;

    case BBC_SCENARIO_STEP_PRESS:
        if (acorn_machine_key_named(machine, step->name, 1) != 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (press): unknown key %s",
                               index + 1, step->name);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return finish_keys(machine, index, cycles_used, timeout_cycles,
                           detail, detail_cap);

    case BBC_SCENARIO_STEP_RELEASE:
        if (acorn_machine_key_named(machine, step->name, 0) != 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (release): unknown key %s",
                               index + 1, step->name);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return finish_keys(machine, index, cycles_used, timeout_cycles,
                           detail, detail_cap);

    case BBC_SCENARIO_STEP_TYPE:
        if (acorn_machine_type_text(machine, step->text) != 0)
        {
            (void)bbc_snprintf(detail, detail_cap,
                               "step %zu (type): cannot queue text",
                               index + 1);
            return BBC_SCENARIO_EXEC_FAIL;
        }
        return finish_keys(machine, index, cycles_used, timeout_cycles,
                           detail, detail_cap);

    default:
        (void)bbc_snprintf(detail, detail_cap,
                           "step %zu (%s): step is not supported by the "
                           "current emulator core",
                           index + 1, step->command);
        return BBC_SCENARIO_EXEC_UNSUPPORTED;
    }
}

bbc_scenario_exec_result_t bbc_scenario_execute(
    const bbc_scenario_t *scenario, bbc_scenario_asset_path_fn asset_path,
    void *asset_user, char *detail, size_t detail_cap)
{
    acorn_machine_t *machine;
    bbc_scenario_exec_result_t result = BBC_SCENARIO_EXEC_PASS;
    uint64_t cycles_used = 0;

    if (scenario == NULL)
    {
        set_detail(detail, detail_cap, "missing scenario");
        return BBC_SCENARIO_EXEC_FAIL;
    }
    machine = acorn_machine_create(strcmp(scenario->model, "electron") == 0
                                       ? ACORN_ELECTRON
                                       : ACORN_BBC);
    if (machine == NULL)
    {
        set_detail(detail, detail_cap, "out of memory creating machine");
        return BBC_SCENARIO_EXEC_FAIL;
    }
    if (strcmp(scenario->model, "modelb") == 0)
    {
        bbc_machine_set_model(acorn_machine_bbc(machine), BBC_MODEL_B);
    }
    else if (strcmp(scenario->model, "bplus") == 0)
    {
        bbc_machine_set_model(acorn_machine_bbc(machine), BBC_MODEL_BPLUS);
    }
    for (size_t r = 0; r < scenario->require_count; r++)
    {
        const char *rom_name = scenario->requires[r];

        if (strcmp(rom_name, "saa5050_font") == 0 &&
            acorn_machine_bbc(machine) != NULL)
        {
            char path[768];
            uint8_t *font = NULL;
            size_t size = 0;

            if (asset_path != NULL &&
                asset_path(asset_user, rom_name, path, sizeof(path)) == 0)
            {
                font = read_asset_file(path, &size);
            }
            if (font == NULL ||
                bbc_machine_set_teletext_font(acorn_machine_bbc(machine),
                                              font, size) != 0)
            {
                free(font);
                set_detail(detail, detail_cap, "cannot load teletext font");
                destroy_machine(machine);
                return BBC_SCENARIO_EXEC_FAIL;
            }
            free(font);
            continue;
        }
        if (strcmp(rom_name, "master128_system_rom") == 0 ||
            strcmp(rom_name, "modelb_mos_rom") == 0 ||
            strcmp(rom_name, "bplus_system_rom") == 0 ||
            strcmp(rom_name, "electron_os_basic_rom") == 0 ||
            strcmp(rom_name, "synthetic_elk_contention_os_rom") == 0 ||
            strcmp(rom_name, "synthetic_elk_overclock_os_rom") == 0 ||
            (strncmp(rom_name, "synthetic_", 10) == 0 &&
             strstr(rom_name, "_video_os_rom") != NULL))
        {
            char path[768];
            uint8_t *rom;
            size_t size = 0;

            if (asset_path == NULL ||
                asset_path(asset_user, rom_name, path, sizeof(path)) != 0)
            {
                (void)bbc_snprintf(detail, detail_cap,
                                   "cannot resolve asset: %s", rom_name);
                destroy_machine(machine);
                return BBC_SCENARIO_EXEC_FAIL;
            }
            rom = read_asset_file(path, &size);
            if (rom == NULL ||
                acorn_machine_load_system_rom(machine, rom, size) != 0)
            {
                free(rom);
                set_detail(detail, detail_cap,
                           "cannot load system ROM image");
                destroy_machine(machine);
                return BBC_SCENARIO_EXEC_FAIL;
            }
            free(rom);
            if (size == BBC_MACHINE_ROM_SIZE &&
                acorn_machine_bbc(machine) != NULL &&
                bbc_machine_model(acorn_machine_bbc(machine)) ==
                    BBC_MODEL_MASTER128)
            {
                static const struct
                {
                    const char *name;
                    int slot;
                } partial_slots[] = {
                    {"roms_basic4_1984_acorn_rom", 12},
                    {"roms_terminal_1984_acorn_rom", 15}
                };
                for (size_t i = 0;
                     i < sizeof(partial_slots) / sizeof(partial_slots[0]);
                     i++)
                {
                    char companion[768];
                    uint8_t *part;
                    size_t part_size = 0;

                    if (asset_path(asset_user, partial_slots[i].name,
                                   companion, sizeof(companion)) != 0)
                    {
                        continue;
                    }
                    part = read_asset_file(companion, &part_size);
                    if (part != NULL &&
                        part_size == BBC_MACHINE_ROM_SIZE)
                    {
                        (void)acorn_machine_set_slot_rom(
                            machine, partial_slots[i].slot, part, part_size);
                    }
                    free(part);
                }
            }
        }
    }
    result = configure_profile(machine, scenario, asset_path, asset_user,
                               detail, detail_cap);
    if (result != BBC_SCENARIO_EXEC_PASS)
    {
        destroy_machine(machine);
        return result;
    }
    for (size_t i = 0; i < scenario->step_count; i++)
    {
        result = run_step(machine, &scenario->steps[i], i, scenario,
                          &cycles_used, asset_path, asset_user, detail,
                          detail_cap);
        if (result != BBC_SCENARIO_EXEC_PASS)
        {
            destroy_machine(machine);
            return result;
        }
    }
    if (detail != NULL && detail_cap > 0)
    {
        (void)bbc_snprintf(detail, detail_cap,
                           "scenario passed (%zu steps, %llu fields)",
                           scenario->step_count,
                           (unsigned long long)((cycles_used +
                                                 acorn_machine_field_cycles(machine) - 1u) /
                                                acorn_machine_field_cycles(machine)));
    }
    destroy_machine(machine);
    return BBC_SCENARIO_EXEC_PASS;
}

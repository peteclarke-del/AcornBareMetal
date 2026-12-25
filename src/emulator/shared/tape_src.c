#include "tape_src.h"

#include "inflate.h"
#include "tape.h"
#include "tape_csw.h"
#include "tape_uef.h"
#include "tape_wav.h"

#include <stdlib.h>
#include <string.h>

#define MAX_TAPE_BYTES (64u * 1024u * 1024u)

typedef enum
{
    SRC_CAPTURE,
    SRC_UEF,
    SRC_CSW,
    SRC_WAV
} src_kind_t;

struct tape_src
{
    src_kind_t kind;

    /* Capture text: the whole edge list. */
    uint64_t *edges;
    size_t count;
    size_t next;

    /* UEF: the decoded file and the generator over it. */
    uint8_t *file;
    tape_uef_t uef;
    tape_csw_t csw;
    tape_wav_t wav;
    size_t file_len;
    int have_edge;
    int ended;
    uint64_t edge;
    uint64_t last;
    uint64_t length;
    int measured;
};

static void set_err(char *err, size_t errcap, const char *text)
{
    size_t i = 0;

    if (err != NULL && errcap != 0)
    {
        for (; text[i] != '\0' && i + 1u < errcap; i++)
        {
            err[i] = text[i];
        }
        err[i] = '\0';
    }
}

static int next_edge(tape_src_t *src, uint64_t *edge)
{
    if (src->kind == SRC_WAV)
    {
        return tape_wav_next(&src->wav, edge);
    }
    return src->kind == SRC_CSW ? tape_csw_next(&src->csw, edge)
                                : tape_uef_next(&src->uef, edge);
}

static int read_memory(void *ctx, uint64_t offset, void *buf, size_t len)
{
    const tape_src_t *src = (const tape_src_t *)ctx;

    if (offset > src->file_len || len > src->file_len - offset)
    {
        return -1;
    }
    memcpy(buf, src->file + offset, len);
    return 0;
}

static tape_src_t *open_wav(uint8_t *file, size_t size, tape_wav_read_fn read,
                            void *ctx, uint64_t file_size, char *err,
                            size_t errcap)
{
    tape_src_t *src = (tape_src_t *)calloc(1, sizeof(*src));

    if (src == NULL)
    {
        free(file);
        set_err(err, errcap, "Out of memory");
        return NULL;
    }
    src->kind = SRC_WAV;
    src->file = file;
    src->file_len = size;
    if (read == NULL)
    {
        read = read_memory;
        ctx = src;
        file_size = size;
    }
    if (tape_wav_open(&src->wav, read, ctx, file_size, err, errcap) != 0)
    {
        tape_src_close(src);
        return NULL;
    }
    src->length = tape_wav_duration(&src->wav);
    return src;
}

tape_src_t *tape_src_open_stream(tape_wav_read_fn read, void *ctx,
                                 uint64_t size, char *err, size_t errcap)
{
    return open_wav(NULL, 0, read, ctx, size, err, errcap);
}

static tape_src_t *open_csw(uint8_t *file, size_t size, char *err,
                            size_t errcap)
{
    tape_src_t *src = (tape_src_t *)calloc(1, sizeof(*src));

    if (src == NULL)
    {
        free(file);
        set_err(err, errcap, "Out of memory");
        return NULL;
    }
    src->kind = SRC_CSW;
    src->file = file;
    src->file_len = size;
    if (tape_csw_init(&src->csw, file, size, err, errcap) != 0)
    {
        tape_src_close(src);
        return NULL;
    }
    return src;
}

static tape_src_t *open_uef(uint8_t *file, size_t size, char *err,
                            size_t errcap)
{
    tape_src_t *src = (tape_src_t *)calloc(1, sizeof(*src));

    if (src == NULL)
    {
        free(file);
        set_err(err, errcap, "Out of memory");
        return NULL;
    }
    src->kind = SRC_UEF;
    src->file = file;
    src->file_len = size;
    if (tape_uef_init(&src->uef, file, size) != 0)
    {
        tape_src_close(src);
        set_err(err, errcap, "Not a tape");
        return NULL;
    }
    return src;
}

static tape_src_t *open_capture(const uint8_t *data, size_t size, char *err,
                                size_t errcap)
{
    tape_src_t *src = (tape_src_t *)calloc(1, sizeof(*src));

    if (src == NULL ||
        tape_parse_edges(data, size, &src->edges, &src->count) != 0)
    {
        free(src);
        set_err(err, errcap, "Out of memory");
        return NULL;
    }
    src->kind = SRC_CAPTURE;
    return src;
}

tape_src_t *tape_src_open(const uint8_t *data, size_t size, char *err,
                          size_t errcap)
{
    uint8_t *file = NULL;
    size_t file_len = 0;

    if (inflate_is_gzip(data, size))
    {
        int rc = inflate_gzip(data, size, &file, &file_len, MAX_TAPE_BYTES);

        if (rc != INFLATE_OK)
        {
            set_err(err, errcap,
                    rc == INFLATE_TOO_BIG ? "Tape too large"
                                          : "Damaged gzip tape");
            return NULL;
        }
        data = file;
        size = file_len;
    }
    if (tape_uef_check(data, size) || tape_csw_check(data, size) ||
        tape_wav_check(data, size))
    {
        int csw = tape_csw_check(data, size);

        if (file == NULL)
        {
            file = (uint8_t *)malloc(size);
            if (file == NULL)
            {
                set_err(err, errcap, "Out of memory");
                return NULL;
            }
            memcpy(file, data, size);
        }
        if (tape_wav_check(data, size))
        {
            return open_wav(file, size, NULL, NULL, 0, err, errcap);
        }
        return csw ? open_csw(file, size, err, errcap)
                   : open_uef(file, size, err, errcap);
    }
    {
        tape_src_t *src = open_capture(data, size, err, errcap);

        free(file);
        return src;
    }
}

void tape_src_close(tape_src_t *src)
{
    if (src != NULL)
    {
        free(src->edges);
        tape_csw_free(&src->csw);
        free(src->file);
        free(src);
    }
}

int tape_src_peek(tape_src_t *src, uint64_t *edge)
{
    if (src == NULL)
    {
        return 0;
    }
    if (src->kind == SRC_CAPTURE)
    {
        if (src->next >= src->count)
        {
            return 0;
        }
        *edge = src->edges[src->next];
        return 1;
    }
    if (!src->have_edge && !src->ended)
    {
        if (next_edge(src, &src->edge))
        {
            src->have_edge = 1;
        }
        else
        {
            src->ended = 1;
        }
    }
    if (!src->have_edge)
    {
        return 0;
    }
    *edge = src->edge;
    return 1;
}

void tape_src_advance(tape_src_t *src)
{
    uint64_t e;

    if (src == NULL)
    {
        return;
    }
    if (src->kind == SRC_CAPTURE)
    {
        if (src->next < src->count)
        {
            src->next++;
        }
    }
    else if (tape_src_peek(src, &e))
    {
        src->last = e;
        src->have_edge = 0;
    }
}

void tape_src_rewind(tape_src_t *src)
{
    if (src == NULL)
    {
        return;
    }
    src->next = 0;
    src->have_edge = 0;
    src->ended = 0;
    src->last = 0;
    if (src->kind == SRC_UEF)
    {
        tape_uef_rewind(&src->uef);
    }
    else if (src->kind == SRC_WAV)
    {
        tape_wav_rewind(&src->wav);
    }
    else if (src->kind == SRC_CSW)
    {
        tape_csw_rewind(&src->csw);
    }
}

uint64_t tape_src_position(const tape_src_t *src)
{
    if (src == NULL)
    {
        return 0;
    }
    if (src->kind != SRC_CAPTURE)
    {
        return src->last;
    }
    return src->next != 0 ? src->edges[src->next - 1u] : 0;
}

/* Length and chunk notes need a pass over the whole tape, so they are worked
 * out when first asked for, not when the tape goes in the deck. */
static void measure(const tape_src_t *csrc)
{
    tape_src_t *src = (tape_src_t *)csrc;
    uint64_t t;

    if (src->measured)
    {
        return;
    }
    src->measured = 1;
    if (src->kind == SRC_UEF)
    {
        tape_uef_t dry;

        if (tape_uef_init(&dry, src->file, src->file_len) != 0)
        {
            return;
        }
        while (tape_uef_next(&dry, &t))
        {
            src->length = t;
        }
        src->uef.note_count = dry.note_count;
        memcpy(src->uef.notes, dry.notes, sizeof(src->uef.notes));
    }
    else if (src->kind == SRC_CSW)
    {
        tape_csw_t dry;
        char err[32];

        if (tape_csw_init(&dry, src->file, src->file_len, err,
                          sizeof(err)) != 0)
        {
            return;
        }
        while (tape_csw_next(&dry, &t))
        {
            src->length = t;
        }
        tape_csw_free(&dry);
    }
}

uint64_t tape_src_length(const tape_src_t *src)
{
    if (src == NULL)
    {
        return 0;
    }
    if (src->kind != SRC_CAPTURE)
    {
        measure(src);
        return src->length;
    }
    return src->count != 0 ? src->edges[src->count - 1u] : 0;
}

unsigned tape_src_block(const tape_src_t *src, unsigned *total)
{
    if (src == NULL || src->kind != SRC_UEF)
    {
        if (total != NULL)
        {
            *total = 0;
        }
        return 0;
    }
    if (total != NULL)
    {
        *total = src->uef.blocks_total;
    }
    return src->uef.blocks;
}

int tape_src_note(const tape_src_t *src, unsigned index, unsigned *chunk_id)
{
    if (src == NULL || src->kind != SRC_UEF)
    {
        return 0;
    }
    measure(src);
    if (index >= src->uef.note_count)
    {
        return 0;
    }
    *chunk_id = src->uef.notes[index];
    return 1;
}

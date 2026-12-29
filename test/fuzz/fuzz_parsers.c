/* Feeds random and mutated bytes to the parsers that read untrusted input:
 * the control line framing and the card commands behind it, the ini reader,
 * UEF tapes, gzip streams, HFE and FSD disc images, the disc boot option and
 * the ROM classifier. Run it built with ASan and UBSan (make fuzz). With
 * -DFUZZ_LIBFUZZER it is a libFuzzer target that exercises all of them on
 * each input. */

#define _XOPEN_SOURCE 700

#include "acorn_boot.h"
#include "bbc_config.h"
#include "bbc_romscan.h"
#include "disc_hfe.h"
#include "disc_open.h"
#include "ctl_host_card.h"
#include "ctl_proto.h"
#include "inflate.h"
#include "tape_uef.h"

#include <ftw.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define INPUT_MAX 4096
#define HFE_BUF 65536u

/* A scratch folder stands in for the card, so ls, put, mv and rm run too. */
static char card_root[128] = "/tmp/acorn-fuzz-XXXXXX";

static int remove_entry(const char *path, const struct stat *st, int type,
                        struct FTW *ftw)
{
    (void)st;
    (void)type;
    (void)ftw;
    return remove(path);
}

static void card_remove(void)
{
    (void)nftw(card_root, remove_entry, 16, FTW_DEPTH | FTW_PHYS);
}

static void card_setup(void)
{
    const char *tmp = getenv("TMPDIR");

    if (tmp != NULL && strlen(tmp) < 100)
        snprintf(card_root, sizeof card_root, "%s/acorn-fuzz-XXXXXX", tmp);
    if (mkdtemp(card_root) == NULL)
    {
        perror("mkdtemp");
        exit(1);
    }
    ctl_host_card_root(card_root);
    atexit(card_remove);
}

static void fuzz_lines(const uint8_t *data, size_t size)
{
    static ctl_ops_t ops;
    ctl_proto_t p;

    ops.card = &ctl_host_card;
    size_t used = 0;
    int idle = 0;

    ctl_proto_init(&p, &ops, NULL, 0, NULL);
    while (used < size && !p.closing && idle < 64)
    {
        size_t n = ctl_proto_receive(&p, data + used, size - used);
        size_t pending;

        used += n;
        idle = n == 0 ? idle + 1 : 0;
        ctl_proto_pending(&p, &pending);
        ctl_proto_sent(&p, pending);
        ctl_proto_pump(&p);
    }
    ctl_files_abort(&p);
}

static void fuzz_tokens(const uint8_t *data, size_t size)
{
    char line[CTL_LINE_MAX + 1];
    char *argv[CTL_ARGV_MAX];
    size_t n = size < CTL_LINE_MAX ? size : CTL_LINE_MAX;

    memcpy(line, data, n);
    line[n] = '\0';
    (void)ctl_tokenize(line, argv, CTL_ARGV_MAX);
}

static void fuzz_ini(const uint8_t *data, size_t size)
{
    static bbc_config_t config;

    bbc_config_defaults(&config);
    (void)bbc_config_parse(&config, (const char *)data, size);
}

static void fuzz_uef(const uint8_t *data, size_t size)
{
    tape_uef_t g;
    uint64_t edge;

    if (tape_uef_check(data, size) && tape_uef_init(&g, data, size) == 0)
    {
        for (int i = 0; i < 200000 && tape_uef_next(&g, &edge); i++)
        {
        }
    }
}

static void fuzz_gzip(const uint8_t *data, size_t size)
{
    uint8_t *out = NULL;
    size_t out_len = 0;

    if (inflate_gzip(data, size, &out, &out_len, 1u << 20) == 0)
        free(out);
    out = NULL;
    if (inflate_raw(data, size, &out, &out_len, 1u << 20) == 0)
        free(out);
}

static void fuzz_catalogue(const uint8_t *data, size_t size)
{
    bbc_romscan_info_t info;

    bbc_romscan_identify(data, size, size, &info);
    bbc_romscan_classify("BBC B/x.rom", data, size, &info);
    (void)acorn_boot_option(data, size, 0);
    (void)acorn_boot_option(data, size, 1);
}

/* Open a track image, read every track and store each back. */
static void disc_walk(uint8_t *file, size_t size)
{
    static disc_track_t t;
    disc_image_t img;

    if (disc_open_tracks(&img, file, size) != 0)
        return;
    for (int cyl = 0; cyl < img.tracks && cyl < 90; cyl++)
        for (int side = 0; side < img.sides && side < 2; side++)
            if (disc_image_load(&img, cyl, side, &t) == 0)
                (void)disc_image_store(&img, cyl, side, &t);
}

/* base copied to dst, then the input over it from offset at. */
static void overlay(uint8_t *dst, const uint8_t *base, size_t len,
                    const uint8_t *data, size_t size, size_t at)
{
    memcpy(dst, base, len);
    at %= len;
    if (size > len - at)
        size = len - at;
    memcpy(dst + at, data, size);
}

/* The input is laid over a valid HFE file and a valid FSD file, near the start
 * so that the header, track table and first track are mutated, and is tried as
 * a file of its own. */
static void fuzz_disc(const uint8_t *data, size_t size)
{
    static uint8_t hfe[HFE_BUF];
    static uint8_t copy[HFE_BUF];
    static size_t hfe_len;
    static const uint8_t fsd[8 + 2 + 1 + 3 + 6 + 128] = {
        'F', 'S', 'D', 0, 0, 0, 0, 0, 't', 0, 0,
        0, 1, 0xFF, 0, 0, 0, 0, 0, 0};
    uint8_t fsd_copy[sizeof fsd];

    if (size > HFE_BUF)
        size = HFE_BUF;
    if (hfe_len == 0)
        hfe_len = disc_hfe_create(hfe, sizeof hfe, 2, 2, DISC_MFM);
    if (size == 0)
        return;
    overlay(copy, hfe, hfe_len, data, size, 4u * data[0]);
    disc_walk(copy, hfe_len);

    overlay(fsd_copy, fsd, sizeof fsd, data, size, data[0]);
    disc_walk(fsd_copy, sizeof fsd);

    memcpy(copy, data, size);
    disc_walk(copy, size);
}

static void fuzz_all(const uint8_t *data, size_t size)
{
    fuzz_lines(data, size);
    fuzz_tokens(data, size);
    fuzz_ini(data, size);
    fuzz_uef(data, size);
    fuzz_gzip(data, size);
    fuzz_disc(data, size);
    fuzz_catalogue(data, size);
}

#ifdef FUZZ_LIBFUZZER

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    static int ready;

    if (!ready)
    {
        card_setup();
        ready = 1;
    }
    fuzz_all(data, size);
    return 0;
}

#else

static uint64_t rng_state = 0x9E3779B97F4A7C15ull;

static uint32_t rng(void)
{
    rng_state ^= rng_state << 13;
    rng_state ^= rng_state >> 7;
    rng_state ^= rng_state << 17;
    return (uint32_t)(rng_state >> 16);
}

/* Inputs that are nearly valid reach deeper than noise does. */
static const struct
{
    const char *text;
    size_t len;
} seeds[] = {
    {"hello\nauth 00\nput a/b 10 DEADBEEF\npeek ram:0 16\nls \"a b\" 0\n"
     "mv a b\nmv b b/c\nrm b\nget a\n", 0},
    {"[modelb]\nram = 32\ndrive0 = a.ssd\n[master128]\ntube_clock = 4\n", 0},
    {"UEF File!\0\x0a\x00\x00\x00\x10\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00\x00", 28},
    {"\x1f\x8b\x08\x00\x00\x00\x00\x00\x00\xff\x01\x03\x00\xfc\xff" "abc", 18},
};

static size_t make_input(uint8_t *buf)
{
    size_t n;

    if (rng() % 4 == 0)
    {
        n = rng() % INPUT_MAX;
        for (size_t i = 0; i < n; i++)
            buf[i] = (uint8_t)rng();
        return n;
    }
    {
        unsigned s = rng() % (sizeof seeds / sizeof seeds[0]);

        n = seeds[s].len != 0 ? seeds[s].len : strlen(seeds[s].text);
        memcpy(buf, seeds[s].text, n);
    }
    for (unsigned m = rng() % 8; m > 0 && n > 0; m--)
    {
        size_t at = rng() % n;

        switch (rng() % 3)
        {
        case 0: buf[at] = (uint8_t)rng(); break;
        case 1: buf[at] ^= (uint8_t)(1u << (rng() % 8)); break;
        default:
            if (n + 8 < INPUT_MAX)
            {
                memmove(buf + at + 4, buf + at, n - at);
                for (int i = 0; i < 4; i++)
                    buf[at + i] = (uint8_t)rng();
                n += 4;
            }
            break;
        }
    }
    return n;
}

int main(int argc, char **argv)
{
    static uint8_t buf[INPUT_MAX + 8];
    unsigned long runs = argc > 1 ? strtoul(argv[1], NULL, 10) : 20000ul;

    card_setup();
    for (unsigned long i = 0; i < runs; i++)
    {
        size_t n = make_input(buf);

        fuzz_all(buf, n);
    }
    printf("fuzz: %lu inputs, no faults\n", runs);
    return 0;
}

#endif

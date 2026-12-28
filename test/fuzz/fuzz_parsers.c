/* Feeds random and mutated bytes to the parsers that read untrusted input:
 * the control line framing, the ini reader, UEF tapes, gzip streams and the
 * disc catalogue reader. Run it built with ASan and UBSan (make fuzz). With
 * -DFUZZ_LIBFUZZER it is a libFuzzer target that exercises all of them on
 * each input. */

#include "acorn_boot.h"
#include "bbc_config.h"
#include "ctl_proto.h"
#include "inflate.h"
#include "tape_uef.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define INPUT_MAX 4096

static void fuzz_lines(const uint8_t *data, size_t size)
{
    static ctl_ops_t ops;
    ctl_proto_t p;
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
    (void)acorn_boot_option(data, size, 0);
    (void)acorn_boot_option(data, size, 1);
}

static void fuzz_all(const uint8_t *data, size_t size)
{
    fuzz_lines(data, size);
    fuzz_tokens(data, size);
    fuzz_ini(data, size);
    fuzz_uef(data, size);
    fuzz_gzip(data, size);
    fuzz_catalogue(data, size);
}

#ifdef FUZZ_LIBFUZZER

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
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
    {"hello\nauth 00\nput a/b 10 DEADBEEF\npeek ram:0 16\nls \"a b\" 0\n", 0},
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

    for (unsigned long i = 0; i < runs; i++)
    {
        size_t n = make_input(buf);

        fuzz_all(buf, n);
    }
    printf("fuzz: %lu inputs, no faults\n", runs);
    return 0;
}

#endif

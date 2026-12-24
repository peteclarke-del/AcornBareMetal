/* basictool: convert BBC BASIC between listings and tokenised programs.
 *
 *   basictool tok   [--basic 2|4] [--escapes] [--auto START,STEP] IN OUT
 *   basictool detok [--basic 2|4] [--escapes] [--lines A-B] IN OUT
 *
 * IN and OUT may be "-" for standard input and output. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "basic_tok.h"

#define BUF_MAX (256 * 1024)

static void usage(void)
{
    fprintf(stderr,
            "usage: basictool tok   [--basic 2|4] [--escapes] "
            "[--auto START,STEP] IN OUT\n"
            "       basictool detok [--basic 2|4] [--escapes] "
            "[--lines A-B] IN OUT\n");
    exit(2);
}

static size_t read_all(const char *path, uint8_t *buf, size_t cap)
{
    FILE *f = strcmp(path, "-") == 0 ? stdin : fopen(path, "rb");
    size_t n;

    if (!f)
    {
        perror(path);
        exit(1);
    }
    n = fread(buf, 1, cap, f);
    if (n == cap && fgetc(f) != EOF)
    {
        fprintf(stderr, "%s: larger than %d bytes\n", path, BUF_MAX);
        exit(1);
    }
    if (f != stdin)
        fclose(f);
    return n;
}

static void write_all(const char *path, const void *buf, size_t n)
{
    FILE *f = strcmp(path, "-") == 0 ? stdout : fopen(path, "wb");

    if (!f || fwrite(buf, 1, n, f) != n)
    {
        perror(path);
        exit(1);
    }
    if (f != stdout && fclose(f) != 0)
    {
        perror(path);
        exit(1);
    }
}

int main(int argc, char **argv)
{
    static uint8_t in[BUF_MAX];
    static uint8_t out[BUF_MAX];
    basic_version_t version = BASIC_II;
    unsigned options = 0;
    int auto_start = 10;
    int auto_step = 0;
    unsigned first = 0;
    unsigned last = 65535;
    int tok;
    int i = 2;
    size_t n;
    long m;

    if (argc < 4)
        usage();
    if (strcmp(argv[1], "tok") == 0)
        tok = 1;
    else if (strcmp(argv[1], "detok") == 0)
        tok = 0;
    else
        usage();
    for (; i < argc - 2; i++)
    {
        if (strcmp(argv[i], "--basic") == 0 && i + 1 < argc - 2)
            version = strcmp(argv[++i], "4") == 0 ? BASIC_IV : BASIC_II;
        else if (strcmp(argv[i], "--escapes") == 0)
            options = BASIC_TOK_ESCAPES;
        else if (tok && strcmp(argv[i], "--auto") == 0 && i + 1 < argc - 2)
        {
            if (sscanf(argv[++i], "%d,%d", &auto_start, &auto_step) != 2 ||
                auto_step <= 0)
                usage();
        }
        else if (!tok && strcmp(argv[i], "--lines") == 0 && i + 1 < argc - 2)
        {
            if (sscanf(argv[++i], "%u-%u", &first, &last) != 2)
                usage();
        }
        else
            usage();
    }
    n = read_all(argv[argc - 2], in, sizeof in);
    if (tok)
    {
        basic_error_t err;

        m = basic_tokenise_program(version, options, (const char *)in, n,
                                   auto_start, auto_step, out, sizeof out,
                                   &err);
        if (m < 0)
        {
            fprintf(stderr, "line %d: %s\n", err.line,
                    basic_error_text(err.error));
            return 1;
        }
    }
    else
    {
        size_t bad = 0;

        m = basic_detokenise_program(version, options, in, n, first, last,
                                     (char *)out, sizeof out, &bad);
        if (m < 0)
        {
            fprintf(stderr, "%s at offset %zu\n", basic_error_text((int)m),
                    bad);
            return 1;
        }
    }
    write_all(argv[argc - 1], out, (size_t)m);
    return 0;
}

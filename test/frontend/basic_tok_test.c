#include "basic_tok.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                     \
    do                                                                  \
    {                                                                   \
        if (!(cond))                                                    \
        {                                                               \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            failures++;                                                 \
        }                                                               \
    } while (0)

static void text_is(basic_version_t v, unsigned opt, const char *src,
                    const uint8_t *want, int want_len)
{
    uint8_t out[300];
    int n = basic_tokenise_text(v, opt, (const uint8_t *)src, strlen(src), out,
                                sizeof out);

    if (n != want_len || (n > 0 && memcmp(out, want, (size_t)n) != 0))
    {
        int i;

        printf("FAIL \"%s\": got %d bytes:", src, n);
        for (i = 0; i < n; i++)
            printf(" %02X", out[i]);
        printf("\n");
        failures++;
    }
}

#define TEXT(src, ...)                                                   \
    do                                                                   \
    {                                                                    \
        static const uint8_t want_[] = {__VA_ARGS__};                    \
        text_is(BASIC_II, 0, src, want_, (int)sizeof want_);             \
    } while (0)

static void program_is(const char *src, int auto_step, const uint8_t *want,
                       long want_len)
{
    uint8_t out[512];
    basic_error_t err;
    long n = basic_tokenise_program(BASIC_II, 0, src, strlen(src), 10,
                                    auto_step, out, sizeof out, &err);

    if (n != want_len || (n > 0 && memcmp(out, want, (size_t)n) != 0))
    {
        printf("FAIL program \"%s\": got %ld (error %d line %d)\n", src, n,
               err.error, err.line);
        failures++;
    }
}

static void test_keywords(void)
{
    /* every table entry is its own token and the table has no repeats */
    int i, j;

    for (i = 0; i < basic_keyword_count; i++)
    {
        const basic_keyword_t *k = &basic_keywords[i];
        uint8_t out[16];
        char text[16];
        int n;

        CHECK(k->token >= 0x80);
        for (j = i + 1; j < basic_keyword_count; j++)
            CHECK(strcmp(k->name, basic_keywords[j].name) != 0);
        if (k->flags & BASIC_KF_FNPROC)
            continue;
        strcpy(text, k->name);
        n = basic_tokenise_text(BASIC_IV, 0, (const uint8_t *)text,
                                strlen(text), out, sizeof out);
        CHECK(n >= 1);
        CHECK(n == 1 || (k->flags & BASIC_KF_LITERAL) == 0);
        if (n >= 1 && !(k->flags & BASIC_KF_PSEUDO))
            CHECK(out[0] == k->token);
    }
    CHECK(basic_keyword_count == 123);
    CHECK(strcmp(basic_token_name(BASIC_II, 0xF1), "PRINT") == 0);
    CHECK(strcmp(basic_token_name(BASIC_II, 0xD0), "PAGE") == 0);
    CHECK(basic_token_name(BASIC_II, 0xCE) == 0);
    CHECK(strcmp(basic_token_name(BASIC_IV, 0xCE), "EDIT") == 0);
}

static void test_text(void)
{
    TEXT("PRINT\"HI\"", 0xF1, 0x22, 'H', 'I', 0x22);
    TEXT(" PRINT", ' ', 0xF1);
    TEXT("P.\"HI\"", 0xF1, 0x22, 'H', 'I', 0x22);
    TEXT("A=PA.", 'A', '=', 0x90);
    TEXT("PRO.X", 0xF2, 'X');
    TEXT("TOTAL", 0xB8, 'T', 'A', 'L');
    TEXT("PRINT\"PRINT\"", 0xF1, 0x22, 'P', 'R', 'I', 'N', 'T', 0x22);
    TEXT("REM PRINT:X", 0xF4, ' ', 'P', 'R', 'I', 'N', 'T', ':', 'X');
    TEXT("DATA A,\"B:\":PRINT", 0xDC, ' ', 'A', ',', '"', 'B', ':', '"', ':',
         'P', 'R', 'I', 'N', 'T');
    TEXT("ENDPROC", 0xE1);
    TEXT("END", 0xE0);
    TEXT("COUNT", 0x9C);
    TEXT("COUNTER=1", 'C', 'O', 'U', 'N', 'T', 'E', 'R', '=', '1');
    TEXT("BAND=1", 'B', 'A', 'N', 'D', '=', '1');
    TEXT("ANDY", 0x80, 'Y');
    TEXT("FNTOTAL", 0xA4, 'T', 'O', 'T', 'A', 'L');
    TEXT("PROCprint", 0xF2, 'p', 'r', 'i', 'n', 't');
    TEXT("FORI=1TO10", 0xE3, 'I', '=', '1', 0xB8, '1', '0');
    TEXT("GET$", 0xBE);
    TEXT("GET", 0xA5);
    TEXT("LEFT$(A$,1)", 0xC0, 'A', '$', ',', '1', ')');
    TEXT("&1 AND", '&', '1', ' ', 0x80);
    TEXT("*FX 15", '*', 'F', 'X', ' ', '1', '5');
    TEXT("X=1:*FX 15", 'X', '=', '1', ':', '*', 'F', 'X', ' ', '1', '5');
    /* the statement form of a pseudo variable only at statement start */
    TEXT("PAGE=&1900", 0xD0, '=', '&', '1', '9', '0', '0');
    TEXT("A=PAGE", 'A', '=', 0x90);
    TEXT("X=1:TIME=0", 'X', '=', '1', ':', 0xD1, '=', '0');
    TEXT("IF TIME>9 THEN TIME=0", 0xE7, ' ', 0x91, '>', '9', ' ', 0x8C, ' ',
         0xD1, '=', '0');
    TEXT("PTR#F=0", 0xCF, '#', 'F', '=', '0');
    /* line numbers */
    TEXT("GOTO 20", 0xE5, ' ', 0x8D, 0x54, 0x54, 0x40);
    TEXT("GOTO 0", 0xE5, ' ', 0x8D, 0x54, 0x40, 0x40);
    TEXT("GOTO 1", 0xE5, ' ', 0x8D, 0x54, 0x41, 0x40);
    TEXT("GOTO 255", 0xE5, ' ', 0x8D, 0x64, 0x7F, 0x40);
    TEXT("GOTO 256", 0xE5, ' ', 0x8D, 0x54, 0x40, 0x41);
    TEXT("GOTO 32767", 0xE5, ' ', 0x8D, 0x60, 0x7F, 0x7F);
    TEXT("ON X GOTO 10,20", 0xEE, ' ', 'X', ' ', 0xE5, ' ', 0x8D, 0x54, 0x4A,
         0x40, ',', 0x8D, 0x54, 0x54, 0x40);
    TEXT("IF A THEN 10 ELSE 20", 0xE7, ' ', 'A', ' ', 0x8C, ' ', 0x8D, 0x54,
         0x4A, 0x40, ' ', 0x8B, ' ', 0x8D, 0x54, 0x54, 0x40);
    TEXT("GOTO A10", 0xE5, ' ', 'A', '1', '0');
    TEXT("X=10", 'X', '=', '1', '0');
    TEXT("LIST 10,20", 0xC9, ' ', 0x8D, 0x54, 0x4A, 0x40, ',', 0x8D, 0x54,
         0x54, 0x40);
    /* BASIC IV */
    {
        static const uint8_t iv[] = {0xFB};
        static const uint8_t ii[] = {'C', 'O', 'L', 'O', 'R'};
        static const uint8_t edit[] = {0xCE, ' ', 0x8D, 0x54, 0x4A, 0x40};

        text_is(BASIC_IV, 0, "COLOR", iv, 1);
        text_is(BASIC_II, 0, "COLOR", ii, 5);
        text_is(BASIC_IV, 0, "EDIT 10", edit, 6);
    }
}

static void test_escapes(void)
{
    static const uint8_t want[] = {0xF1, 0x22, 0xE0, 0x0D, 0x22};
    static const uint8_t brace[] = {'{', '&', 'Z'};
    static const uint8_t bad[] = {0};
    static const uint8_t hi[] = {0xF1, 0x22, 0xE0, 0x22};

    text_is(BASIC_II, BASIC_TOK_ESCAPES, "PRINT\"{&E0}{&0D}\"", want, 5);
    text_is(BASIC_II, BASIC_TOK_ESCAPES, "{&7B}&Z", brace, 3);
    text_is(BASIC_II, BASIC_TOK_ESCAPES, "{&E}", bad, BASIC_E_ESCAPE);
    text_is(BASIC_II, BASIC_TOK_ESCAPES, "{&ZZ}", bad, BASIC_E_ESCAPE);
    text_is(BASIC_II, 0, "PRINT\xE0", bad, BASIC_E_HIGH);
    text_is(BASIC_II, 0, "PRINT\"\xE0\"", hi, 4);
}

static void test_program(void)
{
    static const uint8_t one[] = {0x0D, 0x00, 0x0A, 0x09, 0xF1, 0x22, 'H',
                                  'I',  0x22, 0x0D, 0xFF};
    static const uint8_t two[] = {0x0D, 0x00, 0x0A, 0x05, 0xF1, 0x0D, 0x00,
                                  0x14, 0x05, 0xE0, 0x0D, 0xFF};
    static const uint8_t spaced[] = {0x0D, 0x00, 0x0A, 0x06, ' ', 0xF1, 0x0D,
                                     0xFF};
    static const uint8_t empty[] = {0x0D, 0xFF};
    static const uint8_t autonum[] = {0x0D, 0x00, 0x0A, 0x05, 0xF1, 0x0D,
                                      0x00, 0x14, 0x05, 0xE0, 0x0D, 0xFF};

    program_is("10PRINT\"HI\"\n", 0, one, sizeof one);
    program_is("10PRINT\"HI\"", 0, one, sizeof one);
    program_is("10PRINT\r\n20END\r\n", 0, two, sizeof two);
    program_is("10PRINT\r20END\r", 0, two, sizeof two);
    program_is("10 PRINT\n", 0, spaced, sizeof spaced);
    program_is("\n\n  \n", 0, empty, sizeof empty);
    program_is("10PRINT\n15\n20END\n", 0, two, sizeof two);
    program_is("PRINT\nEND\n", 10, autonum, sizeof autonum);
}

static void test_program_errors(void)
{
    uint8_t out[1100];
    basic_error_t err;
    char big[400];

    CHECK(basic_tokenise_program(BASIC_II, 0, "32768PRINT\n", 11, 0, 0, out,
                                 sizeof out, &err) == -1);
    CHECK(err.error == BASIC_E_NUMBER && err.line == 1);
    CHECK(basic_tokenise_program(BASIC_II, 0, "10PRINT\nEND\n", 12, 0, 0, out,
                                 sizeof out, &err) == -1);
    CHECK(err.error == BASIC_E_NUMBER && err.line == 2);
    CHECK(basic_tokenise_program(BASIC_II, 0, "20END\n10PRINT\n", 14, 0, 0,
                                 out, sizeof out, &err) == -1);
    CHECK(err.error == BASIC_E_ORDER && err.line == 2);
    CHECK(basic_tokenise_program(BASIC_II, 0, "10PRINT\n", 8, 0, 0, out, 6,
                                 &err) == -1);
    CHECK(err.error == BASIC_E_SPACE);
    memset(big, 'X', sizeof big);
    memcpy(big, "10", 2);
    big[2 + 251] = '\n';
    CHECK(basic_tokenise_program(BASIC_II, 0, big, 254, 0, 0, out, sizeof out,
                                 &err) == 4 + 251 + 2);
    big[2 + 251] = 'X';
    big[2 + 252] = '\n';
    CHECK(basic_tokenise_program(BASIC_II, 0, big, 255, 0, 0, out, sizeof out,
                                 &err) == -1);
    CHECK(err.error == BASIC_E_LONG && err.line == 1);
}


static void roundtrip(basic_version_t v, unsigned opt, const char *listing)
{
    static uint8_t prog[4096];
    static char text[4096];
    basic_error_t err;
    size_t bad;
    long n = basic_tokenise_program(v, opt, listing, strlen(listing), 0, 0,
                                    prog, sizeof prog, &err);
    long m;

    CHECK(n > 2);
    if (n < 0)
        return;
    m = basic_detokenise_program(v, opt ? BASIC_DETOK_ESCAPES : 0, prog,
                                 (size_t)n, 0, 65535, text, sizeof text, &bad);
    if (m != (long)strlen(listing) || strcmp(text, listing) != 0)
    {
        printf("FAIL round trip:\n%s---\n%s\n", listing, text);
        failures++;
    }
}

static void test_detokenise(void)
{
    static const uint8_t prog[] = {0x0D, 0x00, 0x0A, 0x09, 0xF1, 0x22, 'H',
                                   'I',  0x22, 0x0D, 0x00, 0x14, 0x05, 0xE0,
                                   0x0D, 0xFF};
    char text[256];
    size_t bad = 99;
    unsigned n;

    CHECK(basic_detokenise_program(BASIC_II, 0, prog, sizeof prog, 0, 65535,
                                   text, sizeof text, &bad) == 18);
    CHECK(strcmp(text, "10PRINT\"HI\"\n20END\n") == 0);
    CHECK(basic_detokenise_program(BASIC_II, 0, prog, sizeof prog, 15, 20,
                                   text, sizeof text, &bad) == 6);
    CHECK(strcmp(text, "20END\n") == 0);
    CHECK(basic_detokenise_program(BASIC_II, 0, prog, sizeof prog - 1, 0,
                                   65535, text, sizeof text, &bad) < 0);
    CHECK(bad == sizeof prog - 2);
    CHECK(basic_detokenise_program(BASIC_II, 0, prog, sizeof prog, 0, 65535,
                                   text, 10, &bad) == BASIC_E_SPACE);

    for (n = 0; n <= 65535; n++)
    {
        uint8_t out[32];
        char want[32];
        uint8_t line[32];
        int t;
        char listing[32];

        sprintf(listing, "GOTO %u", n);
        t = basic_tokenise_text(BASIC_II, 0, (const uint8_t *)listing,
                                strlen(listing), line, sizeof line);
        CHECK(t == 6);
        out[0] = 0x0D;
        out[1] = 0;
        out[2] = 1;
        out[3] = (uint8_t)(4 + t);
        memcpy(out + 4, line, (size_t)t);
        out[4 + t] = 0x0D;
        out[5 + t] = 0xFF;
        CHECK(basic_detokenise_program(BASIC_II, 0, out, (size_t)t + 6, 0,
                                       65535, text, sizeof text, &bad) > 0);
        sprintf(want, "1GOTO %u\n", n);
        if (strcmp(text, want) != 0)
        {
            printf("FAIL line number %u: %s\n", n, text);
            failures++;
            break;
        }
    }

    roundtrip(BASIC_II, 0,
              "10REM PRINT:GOTO 20\n"
              "20 DATA A,\"B:C\":PRINT\n"
              "30FORI=1TO10STEP2:PRINT I:NEXT\n"
              "40IF A THEN 10 ELSE 20\n"
              "50PAGE=&1900:A=PAGE:TIME=0\n"
              "60ON X GOTO 10,20,30\n"
              "70PROCtotal(1):DEFFNx=ENDPROC\n"
              "80*FX 15\n"
              "90 PRINT\"TO\";LEFT$(A$,2);TOTAL\n");
    roundtrip(BASIC_IV, BASIC_TOK_ESCAPES,
              "10EDIT 20\n"
              "20PRINT\"{&E0}{&0D}{&7B}&41\":REM {&80}x\n"
              "30DATA {&FF},{&7B}&\n");
}

int main(void)
{
    test_keywords();
    test_text();
    test_escapes();
    test_program();
    test_program_errors();
    test_detokenise();
    if (failures)
        printf("%d failures\n", failures);
    else
        printf("basic_tok: all passed\n");
    return failures != 0;
}

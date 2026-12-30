/* Unit tests for the problem list, its texts and the line wrapping. */
#include "bbc_problems.h"
#include "bbc_report.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

typedef struct
{
    char line[20][100];
    int n;
} lines_t;

static void collect(void *context, const char *line)
{
    lines_t *l = context;

    if (l->n < 20) {
        snprintf(l->line[l->n++], sizeof(l->line[0]), "%s", line);
    }
}

static void test_add_and_clear(void)
{
    const bbc_problem_t *p;

    bbc_problems_clear();
    CHECK(bbc_problems_count() == 0 && bbc_problems_errors() == 0);
    CHECK(bbc_problems_add(BBC_PROB_INI_KEY_UNKNOWN, "acorn.ini", 7, "rom_fodler") == 0);
    CHECK(bbc_problems_add(BBC_PROB_ROM_SYSTEM_MISSING, "roms/OS12.ROM", 0, NULL) == 0);
    CHECK(bbc_problems_count() == 2 && bbc_problems_errors() == 1);
    p = bbc_problems_get(0);
    CHECK(p != NULL && p->line == 7 && p->level == BBC_PROB_WARN &&
          p->source == BBC_PROB_SRC_CONFIG);
    CHECK(bbc_problems_get(2) == NULL);
    bbc_problems_clear_source(BBC_PROB_SRC_CONFIG);
    CHECK(bbc_problems_count() == 1);
    CHECK(strcmp(bbc_problems_get(0)->file, "roms/OS12.ROM") == 0);
    bbc_problems_clear();
    CHECK(bbc_problems_count() == 0);

    /* One code goes; another from the same source stays. */
    CHECK(bbc_problems_add(BBC_PROB_CRASH_RECORD, NULL, 0, "panic") == 0);
    CHECK(bbc_problems_add(BBC_PROB_CARD_NOT_MOUNTED, NULL, 0, NULL) == 0);
    bbc_problems_clear_code(BBC_PROB_CRASH_RECORD);
    CHECK(bbc_problems_count() == 1 &&
          bbc_problems_get(0)->code == BBC_PROB_CARD_NOT_MOUNTED);
    bbc_problems_clear();
}

static void test_full(void)
{
    bbc_problems_clear();
    for (int i = 0; i < BBC_PROB_MAX; i++) {
        CHECK(bbc_problems_add(BBC_PROB_DISC_FAIL, "acorn.ini", (uint32_t)i + 1u, NULL) == 0);
    }
    CHECK(bbc_problems_add(BBC_PROB_DISC_FAIL, "acorn.ini", 99, NULL) == -1);
    CHECK(bbc_problems_dropped() == 1);
    bbc_problems_clear();
    CHECK(bbc_problems_dropped() == 0);
}

/* Every code has a statement and a fix; the file and detail are long
 * strings that must not overflow. */
static void test_texts(void)
{
    char out[300];
    char file[200];

    memset(file, 'f', sizeof(file) - 1u);
    file[sizeof(file) - 1u] = '\0';
    for (int code = 0; code < BBC_PROB_CODES; code++) {
        const bbc_problem_t *p;

        CHECK(strlen(bbc_problem_what((bbc_prob_code_t)code)) > 8u);
        CHECK(strlen(bbc_problem_fix((bbc_prob_code_t)code)) > 8u);
        bbc_problems_clear();
        bbc_problems_add((bbc_prob_code_t)code, file, 3, "a detail");
        p = bbc_problems_get(0);
        CHECK(p != NULL && strlen(p->file) == BBC_PROB_FILE_MAX - 1u);
        CHECK(bbc_problem_summary(p, out, sizeof(out)) == strlen(out));
    }
    bbc_problems_clear();
    bbc_problems_add(BBC_PROB_INI_VALUE_BAD, "acorn.ini", 4, "ram");
    CHECK(bbc_problem_summary(bbc_problems_get(0), out, sizeof(out)) > 0);
    CHECK(strcmp(out, "Value not accepted: ram (acorn.ini, line 4)") == 0);
    CHECK(bbc_problem_summary(bbc_problems_get(0), out, 10) == 9);
    bbc_problems_clear();
}

static void test_wrap(void)
{
    lines_t l = {{{0}}, 0};

    CHECK(bbc_wrap("one two three four", 9, 2, collect, &l) == 3);
    CHECK(strcmp(l.line[0], "one two") == 0);
    CHECK(strcmp(l.line[1], "  three") == 0);
    CHECK(strcmp(l.line[2], "  four") == 0);

    l.n = 0;
    CHECK(bbc_wrap("abcdefghij kl", 4, 0, collect, &l) == 4);
    CHECK(strcmp(l.line[0], "abcd") == 0 && strcmp(l.line[1], "efgh") == 0);
    CHECK(strcmp(l.line[2], "ij") == 0 && strcmp(l.line[3], "kl") == 0);

    l.n = 0;
    CHECK(bbc_wrap("", 20, 2, collect, &l) == 0);
    CHECK(bbc_wrap("short", 20, 2, collect, &l) == 1 && strcmp(l.line[0], "short") == 0);
}

static void test_format(void)
{
    char out[1024];
    size_t n;

    bbc_problems_clear();
    CHECK(bbc_problems_format(out, sizeof(out), 40) == 0 && out[0] == '\0');
    bbc_problems_add(BBC_PROB_ROM_SYSTEM_MISSING, "roms/OS12.ROM", 0, NULL);
    n = bbc_problems_format(out, sizeof(out), 40);
    CHECK(n == strlen(out) && n > 0);
    CHECK(strncmp(out, "Error: System ROM not found\n  (roms/OS12.ROM)\n", 46) == 0);
    CHECK(strstr(out, "  Fix: ") == NULL);
    CHECK(strstr(out, "Fix: Copy the ROM") != NULL);
    for (const char *p = out; *p != '\0';) {
        const char *e = strchr(p, '\n');

        CHECK(e != NULL && (size_t)(e - p) <= 40u);
        p = e + 1;
    }
    CHECK(bbc_problems_format(out, 20, 40) < 20);
    bbc_problems_clear();
}

static char s_text[BBC_MENU_ROWS][BBC_MENU_COLS + 1];
static uint8_t s_cell[BBC_MENU_ROWS][BBC_MENU_COLS];

static void test_layout(void)
{
    size_t pages;

    bbc_problems_clear();
    pages = bbc_report_layout(s_text, s_cell, "Start-up problems", 0, "Press a key");
    CHECK(pages == 1);
    CHECK(strncmp(s_text[0], "Start-up problems ", 18) == 0);
    CHECK(strncmp(s_text[BBC_MENU_ROWS - 1], "Press a key ", 12) == 0);
    CHECK(strlen(s_text[5]) == BBC_MENU_COLS);

    bbc_problems_add(BBC_PROB_ROM_SYSTEM_MISSING, "roms/OS12.ROM", 0, NULL);
    bbc_problems_add(BBC_PROB_INI_KEY_UNKNOWN, "acorn.ini", 7, "bogus = 1");
    pages = bbc_report_layout(s_text, s_cell, "Start-up problems", 0, "Press a key");
    CHECK(pages == 1);
    CHECK(strncmp(s_text[2], "Error: System ROM not found", 27) == 0);
    CHECK(s_cell[2][0] == BBC_MENU_CELL_OFF && s_cell[3][0] == BBC_MENU_CELL_OFF);
    CHECK(strstr(s_text[2], "roms/OS12.ROM") != NULL);

    /* Enough problems to spill onto a second page, with none cut. */
    for (int i = 0; i < 12; i++) {
        bbc_problems_add(BBC_PROB_INI_KEY_UNKNOWN, "acorn.ini", (uint32_t)i + 1u, "x");
    }
    pages = bbc_report_layout(s_text, s_cell, "Start-up problems", 0, "Press a key");
    CHECK(pages == 2);
    CHECK(strstr(s_text[0], "(page 1 of 2)") != NULL);
    pages = bbc_report_layout(s_text, s_cell, "Start-up problems", 1, "Press a key");
    CHECK(strstr(s_text[0], "(page 2 of 2)") != NULL);
    CHECK(s_text[2][0] != ' ');
    pages = bbc_report_layout(s_text, s_cell, "Start-up problems", 9, "Press a key");
    CHECK(strstr(s_text[0], "(page 2 of 2)") != NULL);
    bbc_problems_clear();
}

static int row_has(const char *needle)
{
    for (int r = 0; r < BBC_MENU_ROWS; r++) {
        if (strstr(s_text[r], needle) != NULL) {
            return 1;
        }
    }
    return 0;
}

static void test_ids(void)
{
    bbc_problem_t p;

    CHECK(strcmp(bbc_problem_id(BBC_PROB_ROM_SYSTEM_MISSING), "rom_system_missing") == 0);
    CHECK(strcmp(bbc_problem_id((bbc_prob_code_t)(BBC_PROB_CODES - 1)), "") != 0);
    CHECK(strcmp(bbc_problem_source_name(BBC_PROB_SRC_INPUT), "input") == 0);
    for (int code = 0; code < BBC_PROB_CODES; code++) {
        CHECK(bbc_problem_id((bbc_prob_code_t)code)[0] != '\0');
    }
    memset(&p, 0, sizeof(p));
    p.code = BBC_PROB_ROM_SYSTEM_SIZE;
    snprintf(p.detail, sizeof(p.detail), "found 12 bytes");
    snprintf(p.file, sizeof(p.file), "roms/OS12.ROM");
    {
        char out[200];

        bbc_problem_text(&p, out, sizeof(out));
        CHECK(strcmp(out, "System ROM is the wrong size: found 12 bytes") == 0);
    }
}

static void test_firstrun(void)
{
    bbc_problems_clear();
    bbc_problems_add(BBC_PROB_ROM_SYSTEM_MISSING, "roms/OS12.ROM", 0, NULL);
    CHECK(bbc_problems_has(BBC_PROB_ROM_SYSTEM_MISSING));
    CHECK(!bbc_problems_has(BBC_PROB_ROM_SIZE));
    bbc_report_firstrun(s_text, s_cell, "BBC B", "http://192.168.1.5:5900");
    CHECK(strncmp(s_text[0], "First run", 9) == 0);
    CHECK(row_has("roms/OS12.ROM") && row_has("BPOS2.ROM") &&
          row_has("MOS320.ROM") && row_has("ELECTRON.ROM"));
    CHECK(row_has("System ROM not found"));
    CHECK(row_has("192.168.1.5:5900") && row_has("control port"));
    CHECK(row_has("Press any key or F11 for the menu"));
    /* The expected-files table keeps its columns, and Found is indented. */
    CHECK(row_has("  BBC B       roms/OS12.ROM        16 KB"));
    CHECK(row_has("  BBC Master  roms/MOS320.ROM     128 KB"));
    CHECK(row_has("  System ROM not found"));
    bbc_report_firstrun(s_text, s_cell, "BBC B", "Off");
    CHECK(row_has("remote = on") && !row_has("still work"));
    bbc_problems_clear();
}

static void test_overflow(void)
{
    char detail[BBC_PROB_DETAIL_MAX];
    static char out[BBC_PROB_FORMAT_MAX];
    char note[100];

    memset(detail, 'd', sizeof(detail) - 1);
    detail[sizeof(detail) - 1] = '\0';
    bbc_problems_clear();
    for (int i = 0; i < 40; i++) {
        bbc_problems_add(BBC_PROB_INI_KEY_UNKNOWN, "acorn.ini", (uint32_t)i + 1u, "x");
    }
    /* Bad ini lines leave room for what the build finds. */
    CHECK(bbc_problems_count() == BBC_PROB_CONFIG_MAX);
    CHECK(bbc_problems_dropped() == 40u - BBC_PROB_CONFIG_MAX);
    CHECK(bbc_problems_add(BBC_PROB_ROM_SYSTEM_MISSING, "roms/OS12.ROM", 0, NULL) == 0);
    CHECK(bbc_problems_has(BBC_PROB_ROM_SYSTEM_MISSING));
    CHECK(bbc_problems_dropped_text(note, sizeof(note)) > 0u);
    CHECK(strstr(note, "24 more problems are not listed") != NULL);
    bbc_problems_format(out, sizeof(out), 78);
    CHECK(strstr(out, "24 more problems are not listed") != NULL);
    bbc_problems_clear_source(BBC_PROB_SRC_CONFIG);
    CHECK(bbc_problems_dropped() == 0u);

    /* Every slot full of the longest texts still fits the buffer. */
    bbc_problems_clear();
    for (int i = 0; i < BBC_PROB_MAX; i++) {
        char file[BBC_PROB_FILE_MAX];

        memset(file, 'f', sizeof(file) - 1);
        file[sizeof(file) - 1] = '\0';
        bbc_problems_add(i % 2 ? BBC_PROB_ROM_SYSTEM_BAD : BBC_PROB_TUBE_NO_ROM,
                         file, 99999, detail);
    }
    CHECK(bbc_problems_count() == BBC_PROB_MAX);
    CHECK(bbc_problems_format(out, sizeof(out), 78) < sizeof(out) - 700u);
    bbc_problems_clear();
}

int main(void)
{
    test_ids();
    test_firstrun();
    test_overflow();
    test_layout();
    test_add_and_clear();
    test_full();
    test_texts();
    test_wrap();
    test_format();
    if (failures == 0) {
        printf("problems tests passed\n");
    }
    return failures != 0;
}

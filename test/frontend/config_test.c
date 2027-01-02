/* Unit tests for the machine configuration file and machine set-up. */
#include "bbc_config.h"
#include "bbc_cost.h"
#include "ctl_config.h"
#include "inflate.h"

#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                       \
    do {                                                                  \
        if (!(cond)) {                                                    \
            printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);        \
            failures++;                                                   \
        }                                                                 \
    } while (0)

static char text[8192];

static void test_defaults(void)
{
    bbc_config_t c;
    const bbc_config_model_t *b = &c.model[BBC_MODEL_B];
    const bbc_config_model_t *m = &c.model[BBC_MODEL_MASTER128];

    bbc_config_defaults(&c);
    CHECK(c.machine == BBC_MODEL_B);
    CHECK(strcmp(b->system_rom, "roms/OS12.ROM") == 0);
    CHECK(b->slot[15].kind == BBC_SLOT_ROM &&
          strcmp(b->slot[15].path, "roms/BASIC2.ROM") == 0);
    CHECK(b->slot[14].kind == BBC_SLOT_ROM);
    CHECK(b->slot[4].kind == BBC_SLOT_EMPTY);
    CHECK(strcmp(m->system_rom, "roms/MOS320.ROM") == 0);
    CHECK(m->slot[4].kind == BBC_SLOT_RAM && m->slot[7].kind == BBC_SLOT_RAM);
    CHECK(strcmp(c.model[BBC_MODEL_BPLUS].system_rom, "roms/BPOS2.ROM") == 0);
    CHECK(c.model[BBC_MODEL_BPLUS].slot[14].kind == BBC_SLOT_ROM);
    CHECK(c.model[BBC_MODEL_BPLUS].slot[15].kind == BBC_SLOT_EMPTY);
    CHECK(bbc_config_slot_builtin(BBC_MODEL_BPLUS, 15) == NULL);
    CHECK(c.drive[0].path[0] == '\0');
    CHECK(c.mmb.path[0] == '\0' && c.mmb.write_protect == 0);
}

static void test_round_trip(void)
{
    bbc_config_t a;
    bbc_config_t b;
    int n;

    bbc_config_defaults(&a);
    a.machine = BBC_MODEL_MASTER128;
    strcpy(a.drive[1].path, "discs/My Games/elite.dsd");
    a.drive[1].write_protect = 1;
    strcpy(a.mmb.path, "MMC/BEEB.MMB");
    a.mmb.write_protect = 1;
    a.model[BBC_MODEL_B].slot[14].kind = BBC_SLOT_EMPTY;
    memset(a.model[BBC_MODEL_B].slot[14].path, 0, BBC_CONFIG_PATH_MAX);
    a.model[BBC_MODEL_B].slot[3].kind = BBC_SLOT_RAM;
    strcpy(a.model[BBC_MODEL_MASTER128].slot[0].path, "roms/BBC Master/x.rom");
    a.model[BBC_MODEL_MASTER128].slot[0].kind = BBC_SLOT_ROM;
    n = bbc_config_format(&a, text, sizeof(text));
    CHECK(n > 0 && (size_t)n == strlen(text));
    bbc_config_defaults(&b);
    CHECK(bbc_config_parse(&b, text, (size_t)n) == 0);
    CHECK(memcmp(&a, &b, sizeof(a)) == 0);
    CHECK(bbc_config_format(&a, text, 40) == -1);
}

static void test_parse(void)
{
    static const char ini[] =
        "# comment\r\n"
        "; another\n"
        "  machine =  Master128  \n"
        "drive0 = discs/a b.ssd\n"
        "drive0_protect = yes\n"
        "drive2 = nope.ssd\n"
        "mmb = mmc/BEEB.MMB\n"
        "mmb_protect = yes\n"
        "colour = green\n"
        "\n"
        "[modelb]\n"
        "system_rom = roms/BBC B/os12.rom\n"
        "slot15 = roms/basic2.rom\n"
        "slot9 = RAM\n"
        "slot16 = x.rom\n"
        "[bplus]\n"
        "slot13 = roms/adfs130.rom\n"
        "[atom]\n"
        "system_rom = os.rom\n"
        "[electron]\n"
        "system_rom = elk.rom\n"
        "slot4 = ram\n"
        "plus1 = on\n"
        "board = mrb\n"
        "mrb_mode = 64k\n"
        "unrestricted_2mhz = off\n"
        "plus3 = on\n"
        "plus3 = off\n"
        "ap5 = on\n"
        "ap5 = off\n"
        "no equals here\n";
    bbc_config_t c;
    const bbc_config_model_t *b = &c.model[BBC_MODEL_B];

    bbc_config_defaults(&c);
    CHECK(bbc_config_parse(&c, ini, sizeof(ini) - 1u) == 6);
    CHECK(c.machine == BBC_MODEL_MASTER128);
    CHECK(strcmp(c.model[BBC_MODEL_ELECTRON].system_rom, "elk.rom") == 0);
    CHECK(c.model[BBC_MODEL_ELECTRON].slot[4].kind == BBC_SLOT_RAM);
    CHECK(c.model[BBC_MODEL_ELECTRON].expansions == ELK_EXP_PLUS1);
    CHECK(c.model[BBC_MODEL_ELECTRON].board == ELK_BOARD_MRB &&
          c.model[BBC_MODEL_ELECTRON].mrb_mode == 2);
    CHECK(bbc_config_model_kind(BBC_MODEL_ELECTRON) == ACORN_ELECTRON);
    CHECK(bbc_config_model_kind(BBC_MODEL_B) == ACORN_BBC);
    CHECK(strcmp(bbc_config_model_id(BBC_MODEL_ELECTRON), "electron") == 0);
    CHECK(strcmp(c.drive[0].path, "discs/a b.ssd") == 0);
    CHECK(c.drive[0].write_protect == 1);
    CHECK(strcmp(c.mmb.path, "mmc/BEEB.MMB") == 0);
    CHECK(c.mmb.write_protect == 1);
    CHECK(strcmp(b->system_rom, "roms/BBC B/os12.rom") == 0);
    CHECK(strcmp(b->font_rom, "roms/SAA5050.ROM") == 0);
    CHECK(strcmp(b->slot[15].path, "roms/basic2.rom") == 0);
    CHECK(b->slot[9].kind == BBC_SLOT_RAM);
    /* The section lists every filled slot, so DNFS has gone. */
    CHECK(b->slot[14].kind == BBC_SLOT_EMPTY);
    CHECK(c.model[BBC_MODEL_MASTER128].slot[4].kind == BBC_SLOT_RAM);
    CHECK(c.model[BBC_MODEL_BPLUS].slot[13].kind == BBC_SLOT_ROM);
    CHECK(c.model[BBC_MODEL_BPLUS].slot[14].kind == BBC_SLOT_EMPTY);
    CHECK(strcmp(c.model[BBC_MODEL_BPLUS].system_rom, "roms/BPOS2.ROM") == 0);
    CHECK(bbc_config_parse(&c, "machine = BPlus\n", 16) == 0);
    CHECK(c.machine == BBC_MODEL_BPLUS);
}

/* Paths up to the full 255 characters survive a save and load, and an
 * over-long section header still ends the section before it. */
static void test_long_lines(void)
{
    bbc_config_t a;
    bbc_config_t b;
    char header[400];
    char ini[1024];
    int n;

    bbc_config_defaults(&a);
    memset(a.drive[0].path, 'x', BBC_CONFIG_PATH_MAX - 1);
    memset(a.model[BBC_MODEL_B].slot[3].path, 'y', BBC_CONFIG_PATH_MAX - 1);
    a.model[BBC_MODEL_B].slot[3].kind = BBC_SLOT_ROM;
    n = bbc_config_format(&a, text, sizeof(text));
    bbc_config_defaults(&b);
    CHECK(n > 0 && bbc_config_parse(&b, text, (size_t)n) == 0);
    CHECK(memcmp(&a, &b, sizeof(a)) == 0);

    /* A shorter value over a default leaves nothing of it behind. */
    bbc_config_defaults(&a);
    bbc_config_defaults(&b);
    strcpy(ini, "[modelb]\nsystem_rom = OS.ROM\nslot15 = roms/BASIC2.ROM\n"
                "slot14 = roms/DNFS.ROM\n");
    CHECK(bbc_config_parse(&b, ini, strlen(ini)) == 0);
    strcpy(a.model[BBC_MODEL_B].system_rom, "OS.ROM");
    CHECK(memcmp(&a, &b, sizeof(a)) != 0);
    memset(a.model[BBC_MODEL_B].system_rom, 0, BBC_CONFIG_PATH_MAX);
    strcpy(a.model[BBC_MODEL_B].system_rom, "OS.ROM");
    CHECK(memcmp(&a, &b, sizeof(a)) == 0);

    memset(header, 'z', sizeof(header));
    header[0] = '[';
    header[sizeof(header) - 2] = ']';
    header[sizeof(header) - 1] = '\0';
    snprintf(ini, sizeof(ini), "[modelb]\n%s\nslot2 = ram\n", header);
    bbc_config_defaults(&b);
    CHECK(bbc_config_parse(&b, ini, strlen(ini)) == 2);
    CHECK(b.model[BBC_MODEL_B].slot[2].kind == BBC_SLOT_EMPTY);
}

typedef struct
{
    int n;
    unsigned line[16];
    int why[16];
    char text[16][BBC_CONFIG_BAD_TEXT];
} bad_log_t;

static void bad_note(void *ctx, unsigned line, bbc_prob_code_t why,
                     const char *text)
{
    bad_log_t *l = ctx;

    if (l->n < 16)
    {
        l->line[l->n] = line;
        l->why[l->n] = (int)why;
        snprintf(l->text[l->n], sizeof(l->text[0]), "%s", text);
        l->n++;
    }
}

static void test_bad_lines(void)
{
    char longline[200];
    char ini[400];
    bad_log_t l;
    bbc_config_t c;

    memset(longline, 'k', sizeof(longline));
    memcpy(longline + sizeof(longline) - 5, " = 1", 5);
    snprintf(ini, sizeof(ini),
             "machine = modelb\n"          /* 1 ok */
             "# comment\n"                 /* 2 */
             "bogus = 1\n"                 /* 3 unknown key */
             "fps = maybe\n"               /* 4 bad value */
             "no equals here\n"            /* 5 */
             "%s\n"                        /* 6 too long */
             "[nosuchmodel]\n"             /* 7 unknown section */
             "slot4 = ram\n"               /* 8 skipped */
             "[modelb\n"                   /* 9 bad header */
             "slot5 = ram\n"               /* 10 skipped */
             "[bplus]\n"                   /* 11 */
             "slot99 = ram\n"              /* 12 unknown key */
             "ram = 7\n",                  /* 13 bad value */
             longline);
    memset(&l, 0, sizeof(l));
    bbc_config_defaults(&c);
    CHECK(bbc_config_parse_ex(&c, ini, strlen(ini), bad_note, &l) == 10);
    CHECK(l.n == 10);
    CHECK(l.line[0] == 3 && l.why[0] == BBC_PROB_INI_KEY_UNKNOWN);
    CHECK(strcmp(l.text[0], "bogus = 1") == 0);
    CHECK(l.line[1] == 4 && l.why[1] == BBC_PROB_INI_VALUE_BAD);
    CHECK(l.line[2] == 5 && l.why[2] == BBC_PROB_INI_NO_EQUALS);
    CHECK(l.line[3] == 6 && l.why[3] == BBC_PROB_INI_TOO_LONG);
    CHECK(strlen(l.text[3]) == BBC_CONFIG_BAD_TEXT - 1);
    CHECK(l.line[4] == 7 && l.why[4] == BBC_PROB_INI_SECTION_UNKNOWN);
    CHECK(l.line[5] == 8 && l.why[5] == BBC_PROB_INI_NO_SECTION);
    CHECK(l.line[6] == 9 && l.why[6] == BBC_PROB_INI_SECTION_BAD);
    CHECK(l.line[7] == 10 && l.why[7] == BBC_PROB_INI_NO_SECTION);
    CHECK(l.line[8] == 12 && l.why[8] == BBC_PROB_INI_KEY_UNKNOWN);
    CHECK(l.line[9] == 13 && l.why[9] == BBC_PROB_INI_VALUE_BAD);
}

static void test_builtin_slots(void)
{
    CHECK(bbc_config_slot_builtin(BBC_MODEL_MASTER128, 4) != NULL);
    CHECK(bbc_config_slot_builtin(BBC_MODEL_MASTER128, 15) != NULL);
    CHECK(bbc_config_slot_builtin(BBC_MODEL_MASTER128, 8) == NULL);
    CHECK(bbc_config_slot_builtin(BBC_MODEL_B, 4) == NULL);
}

static void test_disc_kind(void)
{
    bbc_disc_layout_t layout;
    int sides;

    CHECK(bbc_config_disc_kind("a/GAME.SSD", &layout, &sides) == 0 &&
          layout == BBC_DISC_DFS && sides == 1);
    CHECK(bbc_config_disc_kind("x.dsd", &layout, &sides) == 0 &&
          layout == BBC_DISC_DFS && sides == 2);
    CHECK(bbc_config_disc_kind("x.adl", &layout, &sides) == 0 &&
          layout == BBC_DISC_ADFS && sides == 2);
    CHECK(bbc_config_disc_kind("x.adm", &layout, &sides) == 0 &&
          layout == BBC_DISC_ADFS && sides == 1);
    CHECK(bbc_config_disc_kind("x.HFE", &layout, &sides) == 0 && sides == 0);
    CHECK(bbc_config_disc_kind("x.fsd", &layout, &sides) == 0 && sides == 0);
    CHECK(bbc_config_disc_size(BBC_DISC_DFS, 0) == 0u);
    CHECK(bbc_config_disc_kind("x.uef", &layout, &sides) == -1);
    CHECK(bbc_config_disc_kind(".ssd", &layout, &sides) == -1);
    CHECK(bbc_config_disc_size(BBC_DISC_DFS, 2) == 409600u);
    CHECK(bbc_config_disc_size(BBC_DISC_ADFS, 2) == 655360u);
}

/* In-memory card for bbc_config_build. */
typedef struct {
    const char *name;
    size_t size;
    uint8_t fill;
} fake_file_t;

static const fake_file_t k_files[] = {
    {"roms/OS12.ROM", 16384, 0xC0},
    {"roms/BASIC2.ROM", 16384, 0x42},
    {"half.rom", 8192, 0x88},
    {"bad32.rom", 32768, 0x42},
    {"carrier32.rom", 32768, 0x43},
    {"amxhalf.rom", 16384, 0x44},
    {"roms/BPOS2.ROM", 32768, 0xB0},
    {"roms/DFS223.ROM", 16384, 0x23},
    {"odd.rom", 1000, 0x11},
    {"roms/Tube.rom", 4096, 0x22},
    {"roms/host.rom", 16384, 0x99},
    {"roms/dfs.rom", 16384, 0x00},
    {"ELKADFS.ROM", 16384, 0x00},
    {"ELKDFS.ROM", 16384, 0x3D},
    {"roms/adfs130.rom", 16384, 0x00},
    {"nvram/modelb-8000.bin", 16384, 0x5A},
    {"scsi/hd0.dat", 64 * 256, 0x77},
    {"scsi/hd0.dsc", 33, 0x00},
};

typedef struct {
    int notes;
    char last[300];
} notes_t;

static const char k_dnfs[] = "roms/BBC B/MAME/bbcb/dnfs120-201666.rom";

/* Set the last four bytes so the CRC-32 of the buffer is target. */
static void forge_crc(uint8_t *buf, size_t n, uint32_t target)
{
    uint32_t reg = ~inflate_crc32(0, buf, n - 4u);
    uint32_t want = ~target;

    for (int i = 0; i < 32; i++) {
        want = (want & 0x80000000u) != 0u ? ((want ^ 0xEDB88320u) << 1) | 1u
                                          : want << 1;
    }
    want ^= reg;
    for (int i = 0; i < 4; i++) {
        buf[n - 4u + (size_t)i] = (uint8_t)(want >> (8 * i));
    }
}

static uint8_t *fake_read(void *context, const char *path, size_t *size)
{
    (void)context;
    for (size_t i = 0; i < sizeof(k_files) / sizeof(k_files[0]); i++) {
        if (strcmp(k_files[i].name, path) == 0) {
            uint8_t *data = malloc(k_files[i].size);

            memset(data, k_files[i].fill, k_files[i].size);
            if (k_files[i].fill == 0xC0 || k_files[i].fill == 0xB0) {
                data[k_files[i].size - 4] = 0x00;
                data[k_files[i].size - 3] = 0xD9;
            }
            if (strcmp(path, "amxhalf.rom") == 0) {
                forge_crc(data, k_files[i].size, 0xB8AB60BDu);
            }
            if (strcmp(path, "roms/host.rom") == 0) {
                memcpy(data + 0x18C7, "ELECTRON TUBE HOST 1.10", 23);
            }
            if (strcmp(path, "ELKADFS.ROM") == 0 ||
                strcmp(path, "roms/adfs130.rom") == 0) {
                /* A service ROM titled ADFS with a copyright string. */
                data[6] = 0xC2;
                data[7] = 0x0E;
                memcpy(data + 9, "ADFS", 5);
                memcpy(data + 0x0E, "\0(C)1983", 9);
                if (path[0] == 'r') {
                    data[0x7FF] = 0x77;
                }
            }
            if (strcmp(path, "roms/dfs.rom") == 0) {
                /* The one filing system ROM the scan knows as a Tube host. */
                FILE *f = fopen(k_dnfs, "rb");

                if (f != NULL) {
                    if (fread(data, 1, k_files[i].size, f) == 0) {
                        memset(data, 0, k_files[i].size);
                    }
                    fclose(f);
                }
            }
            *size = k_files[i].size;
            return data;
        }
    }
    return NULL;
}

static void fake_note(void *context, const char *text)
{
    notes_t *n = context;

    n->notes++;
    snprintf(n->last, sizeof(n->last), "%s", text);
}

typedef struct
{
    int n;
    int code[8];
    char file[8][BBC_PROB_FILE_MAX];
    char detail[8][BBC_PROB_DETAIL_MAX];
} reports_t;

static void fake_report(void *context, bbc_prob_code_t code, const char *file,
                        const char *detail)
{
    reports_t *r = context;

    if (r->n < 8)
    {
        r->code[r->n] = (int)code;
        snprintf(r->file[r->n], sizeof(r->file[0]), "%s", file ? file : "");
        snprintf(r->detail[r->n], sizeof(r->detail[0]), "%s",
                 detail ? detail : "");
        r->n++;
    }
}

/* A ROM that sits on a carrier board: named by the slot, refused when it is
 * unknown or only part of an image. */
static void test_carrier_slots(void)
{
    bbc_config_t c;
    reports_t r;
    bbc_config_io_t io = {&r, fake_read, NULL, NULL, 0, 0, NULL, fake_report};
    bbc_machine_t *m = bbc_machine_create();
    bbc_config_model_t *b = &c.model[BBC_MODEL_B];

    memset(&r, 0, sizeof(r));
    bbc_config_defaults(&c);
    b->font_rom[0] = '\0';
    b->slot[14].kind = BBC_SLOT_EMPTY;
    strcpy(b->slot[2].path, "carrier32.rom");
    b->slot[2].kind = BBC_SLOT_ROM;
    strcpy(b->slot[3].path, "carrier32.rom");
    b->slot[3].kind = BBC_SLOT_ROM;
    strcpy(b->slot[3].carrier, "cciword");
    strcpy(b->slot[4].path, "amxhalf.rom");
    b->slot[4].kind = BBC_SLOT_ROM;
    CHECK(bbc_config_build(&c, m, &io) == 0);
    CHECK(r.n == 2);
    CHECK(r.code[0] == BBC_PROB_ROM_CARRIER &&
          strcmp(r.file[0], "carrier32.rom") == 0 &&
          strstr(r.detail[0], "32 KB") != NULL);
    CHECK(r.code[1] == BBC_PROB_ROM_HALF &&
          strstr(r.detail[1], "AMX Design") != NULL);
    CHECK(bbc_machine_carrier_bank(m, 3) == 0);
    CHECK(bbc_machine_carrier_bank(m, 2) == -1);
    bbc_machine_destroy(m);
}

static void test_carrier_key(void)
{
    bbc_config_t c;
    char out[8192];
    const char *ini = "[modelb]\nslot5 = roms/big.rom\nslot5_carrier = cciword\n"
                      "slot6_carrier = auto\nslot7_carrier = nonesuch\n";

    bbc_config_defaults(&c);
    CHECK(bbc_config_parse(&c, ini, strlen(ini)) == 1);
    CHECK(strcmp(c.model[BBC_MODEL_B].slot[5].carrier, "cciword") == 0);
    CHECK(c.model[BBC_MODEL_B].slot[6].carrier[0] == '\0');
    CHECK(c.model[BBC_MODEL_B].slot[7].carrier[0] == '\0');
    CHECK(bbc_config_format(&c, out, sizeof out) > 0);
    CHECK(strstr(out, "slot5_carrier = cciword") != NULL);
    CHECK(strstr(out, "slot6_carrier") == NULL);
}

static void test_build_reports(void)
{
    bbc_config_t c;
    reports_t r;
    bbc_config_io_t io = {&r, fake_read, NULL, NULL, 0, 0, NULL, fake_report};
    bbc_machine_t *m = bbc_machine_create();
    bbc_config_model_t *b = &c.model[BBC_MODEL_B];

    memset(&r, 0, sizeof(r));
    bbc_config_defaults(&c);
    b->font_rom[0] = '\0';
    b->slot[14].kind = BBC_SLOT_EMPTY;
    strcpy(b->slot[2].path, "odd.rom");
    b->slot[2].kind = BBC_SLOT_ROM;
    strcpy(b->slot[3].path, "gone.rom");
    b->slot[3].kind = BBC_SLOT_ROM;
    CHECK(bbc_config_build(&c, m, &io) == 0);
    CHECK(r.n == 2);
    CHECK(r.code[0] == BBC_PROB_ROM_SIZE && strcmp(r.file[0], "odd.rom") == 0);
    CHECK(r.code[1] == BBC_PROB_ROM_MISSING &&
          strcmp(r.file[1], "gone.rom") == 0);
    bbc_machine_destroy(m);

    m = bbc_machine_create();
    r.n = 0;
    c.machine = BBC_MODEL_MASTER128;
    CHECK(bbc_config_build(&c, m, &io) == -1);
    CHECK(r.n == 1 && r.code[0] == BBC_PROB_ROM_SYSTEM_MISSING &&
          strcmp(r.file[0], "roms/MOS320.ROM") == 0);
    r.n = 0;
    strcpy(c.model[BBC_MODEL_MASTER128].system_rom, "half.rom");
    CHECK(bbc_config_build(&c, m, &io) == -1);
    CHECK(r.n == 1 && r.code[0] == BBC_PROB_ROM_SYSTEM_SIZE &&
          strcmp(r.file[0], "half.rom") == 0 &&
          strncmp(r.detail[0], "found ", 6) == 0);
    r.n = 0;
    strcpy(c.model[BBC_MODEL_MASTER128].system_rom, "bad32.rom");
    CHECK(bbc_config_build(&c, m, &io) == -1);
    CHECK(r.n == 1 && r.code[0] == BBC_PROB_ROM_SYSTEM_BAD &&
          strcmp(r.file[0], "bad32.rom") == 0);
    bbc_machine_destroy(m);
}

static void test_build(void)
{
    bbc_config_t c;
    notes_t notes = {0, ""};
    bbc_config_io_t io = {&notes, fake_read, fake_note, NULL, 0, 0, NULL, NULL};
    bbc_machine_t *m = bbc_machine_create();
    bbc_config_model_t *b = &c.model[BBC_MODEL_B];

    bbc_config_defaults(&c);
    b->font_rom[0] = '\0';
    b->slot[14].kind = BBC_SLOT_EMPTY;
    strcpy(b->slot[1].path, "half.rom");
    b->slot[1].kind = BBC_SLOT_ROM;
    strcpy(b->slot[2].path, "odd.rom");
    b->slot[2].kind = BBC_SLOT_ROM;
    strcpy(b->slot[3].path, "gone.rom");
    b->slot[3].kind = BBC_SLOT_ROM;
    CHECK(bbc_config_build(&c, m, &io) == 0);
    CHECK(bbc_machine_model(m) == BBC_MODEL_B);
    CHECK(bbc_machine_has_system_rom(m));
    CHECK(notes.notes == 2);
    CHECK(strcmp(notes.last, "cannot read ROM gone.rom") == 0);
    bbc_machine_destroy(m);

    m = bbc_machine_create();
    notes.notes = 0;
    c.machine = BBC_MODEL_MASTER128;
    CHECK(bbc_config_build(&c, m, &io) == -1);
    CHECK(notes.notes == 1 &&
          strcmp(notes.last, "cannot read system ROM roms/MOS320.ROM") == 0);
    strcpy(c.model[BBC_MODEL_MASTER128].system_rom, "half.rom");
    CHECK(bbc_config_build(&c, m, &io) == -1);
    CHECK(strcmp(notes.last, "half.rom is not a system ROM") == 0);
    bbc_machine_destroy(m);

    /* The B+ ROM brings BASIC into slot 15. */
    m = bbc_machine_create();
    notes.notes = 0;
    c.machine = BBC_MODEL_BPLUS;
    c.model[BBC_MODEL_BPLUS].font_rom[0] = '\0';
    CHECK(bbc_config_build(&c, m, &io) == 0 && notes.notes == 0);
    CHECK(bbc_machine_model(m) == BBC_MODEL_BPLUS);
    CHECK(bbc_machine_peek_memory(m, 0xFFFD) == 0xD9);
    bbc_machine_reset(m, BBC_MACHINE_RESET_COLD);
    CHECK(bbc_machine_peek_memory(m, 0x8000) == 0xB0);
    bbc_machine_destroy(m);
}

static int parse_text(bbc_config_t *c, const char *ini)
{
    return bbc_config_parse(c, ini, strlen(ini));
}

static void test_case(void)
{
    bbc_config_t a, b;
    char text[8192];

    bbc_config_defaults(&a);
    CHECK(a.case_.preset == BBC_CASE_NONE && a.case_.power.pin == BBC_CASE_NO_PIN);
    (void)bbc_config_format(&a, text, sizeof(text));
    CHECK(strstr(text, "case") == NULL);

    /* A preset fills the pins, and its fan. */
    b = a;
    CHECK(parse_text(&b, "case = geekworm-xc1\n") == 0);
    CHECK(b.case_.preset == BBC_CASE_GEEKWORM_XC1 && b.case_.power.pin == 4 &&
          b.case_.hold.pin == 17 && b.case_.hold2.pin == 27 && b.fan.pin == 18);
    (void)bbc_config_format(&b, text, sizeof(text));
    CHECK(strstr(text, "case = geekworm-xc1") != NULL &&
          strstr(text, "case_power_pin") == NULL && strstr(text, "fan_pin") == NULL);

    /* Aliases, and a key overrides the preset in either order. */
    b = a;
    CHECK(parse_text(&b, "case_led_pin = 21\ncase = MegaPi\ncase_power_active = high\n") == 0);
    CHECK(b.case_.preset == BBC_CASE_RETROFLAG && b.case_.led.pin == 21 &&
          b.case_.power.pin == 3 && b.case_.power.active_high);
    (void)bbc_config_format(&b, text, sizeof(text));
    CHECK(strstr(text, "case = retroflag") != NULL && strstr(text, "case_led_pin = 21") != NULL &&
          strstr(text, "case_power_active = high") != NULL && strstr(text, "case_reset") == NULL);
    {
        bbc_config_t c = a;

        CHECK(parse_text(&c, text) == 0 && c.case_.led.pin == 21 &&
              c.case_.power.active_high && c.case_.reset.pin == 2);
    }

    /* The fan key wins over the preset's fan, including off. */
    b = a;
    CHECK(parse_text(&b, "case = geekworm-xc1\nfan_pin = off\n") == 0 &&
          b.fan.pin == BBC_FAN_NO_PIN);
    (void)bbc_config_format(&b, text, sizeof(text));
    CHECK(strstr(text, "fan_pin = off") != NULL);
    b = a;
    CHECK(parse_text(&b, "fan_pin = 20\ncase = geekworm-xc1\n") == 0 && b.fan.pin == 20);

    /* A pin with no preset is a custom case. */
    b = a;
    CHECK(parse_text(&b, "case_power_pin = 5\ncase_power_mode = latching\n"
                         "case_reset_short = none\ncase_reset_long = none\n") == 0);
    CHECK(b.case_.preset == BBC_CASE_CUSTOM && b.case_.power.pin == 5 &&
          b.case_.reset.pin == BBC_CASE_NO_PIN &&
          b.case_.power_mode == BBC_CASE_POWER_LATCHING &&
          b.case_.reset_short == BBC_CASE_SHORT_NONE &&
          b.case_.reset_long == BBC_CASE_LONG_NONE);
    (void)bbc_config_format(&b, text, sizeof(text));
    CHECK(strstr(text, "case = custom") != NULL && strstr(text, "case_power_pin = 5") != NULL &&
          strstr(text, "case_power_mode = latching") != NULL &&
          strstr(text, "case_reset_short = none") != NULL &&
          strstr(text, "case_reset_long = none") != NULL);

    /* A pin switched off in a preset. */
    b = a;
    CHECK(parse_text(&b, "case = retroflag\ncase_led_pin = off\n") == 0 &&
          b.case_.led.pin == BBC_CASE_NO_PIN);
    (void)bbc_config_format(&b, text, sizeof(text));
    CHECK(strstr(text, "case_led_pin = off") != NULL);

    /* The menu's choice drops the user's keys. */
    bbc_config_case_select(&b, BBC_CASE_RETROFLAG_GPI);
    CHECK(b.case_.preset == BBC_CASE_RETROFLAG_GPI && b.case_.power.pin == 26 &&
          b.case_.led.pin == BBC_CASE_NO_PIN && b.fan.pin == BBC_FAN_NO_PIN);
    bbc_config_case_select(&b, BBC_CASE_NONE);
    CHECK(b.case_.power.pin == BBC_CASE_NO_PIN);

    /* Bad values are refused and change nothing. */
    b = a;
    CHECK(parse_text(&b, "case = nonsense\n") == 1 && b.case_.preset == BBC_CASE_NONE);
    CHECK(parse_text(&b, "case_power_pin = 28\n") == 1);
    CHECK(parse_text(&b, "case_power_pin = x\n") == 1);
    CHECK(parse_text(&b, "case_led_active = up\n") == 1);
    CHECK(parse_text(&b, "case_power_mode = sticky\n") == 1);
    CHECK(parse_text(&b, "case_reset_short = reset\n") == 1);
    CHECK(parse_text(&b, "case_reset_long = break\n") == 1);
    CHECK(b.case_.preset == BBC_CASE_NONE && b.case_.power.pin == BBC_CASE_NO_PIN);
}

static void test_fan(void)
{
    bbc_config_t a, b;
    char text[8192];

    bbc_config_defaults(&a);
    CHECK(a.fan.pin == BBC_FAN_NO_PIN && a.fan.on_c == 60 && a.fan.off_c == 50 &&
          a.fan.active_high);
    (void)bbc_config_format(&a, text, sizeof(text));
    CHECK(strstr(text, "fan_") == NULL);

    b = a;
    CHECK(parse_text(&b, "fan_pin = 14\nfan_on = 65\nfan_off = 55\n"
                         "fan_active = Low\n") == 0 &&
          b.fan.pin == 14 && b.fan.on_c == 65 && b.fan.off_c == 55 &&
          !b.fan.active_high);
    (void)bbc_config_format(&b, text, sizeof(text));
    CHECK(strstr(text, "fan_pin = 14") != NULL && strstr(text, "fan_on = 65") != NULL &&
          strstr(text, "fan_off = 55") != NULL && strstr(text, "fan_active = low") != NULL);
    a = b;
    CHECK(parse_text(&a, "fan_pin = off\n") == 0 && a.fan.pin == BBC_FAN_NO_PIN);
    /* Thresholds and level survive a save with the pin off. */
    (void)bbc_config_format(&a, text, sizeof(text));
    CHECK(strstr(text, "fan_pin") == NULL && strstr(text, "fan_on = 65") != NULL &&
          strstr(text, "fan_off = 55") != NULL && strstr(text, "fan_active = low") != NULL);

    /* The pair may come in either order. */
    b = a;
    CHECK(parse_text(&b, "fan_off = 40\nfan_on = 45\n") == 0 &&
          b.fan.on_c == 45 && b.fan.off_c == 40);
    /* Pins nothing can use, and values that are not numbers, are refused. */
    b = a;
    CHECK(parse_text(&b, "fan_pin = 2\n") == 1 && b.fan.pin == BBC_FAN_NO_PIN);
    CHECK(parse_text(&b, "fan_pin = 15\n") == 1 && b.fan.pin == BBC_FAN_NO_PIN);
    CHECK(parse_text(&b, "fan_pin = x\n") == 1);
    CHECK(parse_text(&b, "fan_pin = 45\n") == 0 && b.fan.pin == 45);
    CHECK(parse_text(&b, "fan_active = up\n") == 1);
    CHECK(parse_text(&b, "fan_on = hot\n") == 1 && b.fan.on_c == 65);
    CHECK(parse_text(&b, "fan_on = 120\n") == 1 && b.fan.on_c == 65);
    /* An off point at or above the on point puts both back to the defaults. */
    CHECK(parse_text(&b, "fan_on = 50\nfan_off = 50\n") == 1 &&
          b.fan.on_c == 60 && b.fan.off_c == 50);
}

static void test_ram(void)
{
    bbc_config_t c;

    bbc_config_defaults(&c);
    CHECK(bbc_config_ram_kb(&c.model[BBC_MODEL_B], BBC_MODEL_B) == 32);
    CHECK(bbc_config_ram_kb(&c.model[BBC_MODEL_BPLUS], BBC_MODEL_BPLUS) == 64);
    CHECK(bbc_config_parse(&c, "[modelb]\nram = 16\n[bplus]\nram = 128\n",
                           36) == 0);
    CHECK(c.model[BBC_MODEL_B].ram_kb == 16);
    CHECK(c.model[BBC_MODEL_BPLUS].ram_kb == 128);
    CHECK(bbc_config_format(&c, text, sizeof(text)) > 0);
    CHECK(strstr(text, "ram = 16\n") != NULL);
    CHECK(strstr(text, "ram = 128\n") != NULL);

    /* A size the model cannot have is not understood. */
    CHECK(bbc_config_parse(&c, "[modelb]\nram = 64\n", 18) == 1);
    CHECK(bbc_config_parse(&c, "[master128]\nram = 32\n", 21) == 1);
    CHECK(bbc_config_parse(&c, "[bplus]\nram = 32\n", 17) == 1);
    CHECK(bbc_config_parse(&c, "[modelb]\nram = 12\n", 18) == 1);
    CHECK(c.model[BBC_MODEL_B].ram_kb == 16 &&
          c.model[BBC_MODEL_BPLUS].ram_kb == 128);

    /* Numbers are plain decimal and bounded: no wrap, sign or trailing junk. */
    {
        static const char *const bad[] = {
            "[modelb]\nram = 4294967328\n", "[modelb]\nram = 99999999999999999999999999999\n",
            "[modelb]\nram = -32\n", "[modelb]\nram = +32\n", "[modelb]\nram = 32k\n",
            "[master128]\nmusic5000_gain = 4294967297\n", "[master128]\nmusic5000_gain = 0\n",
            "[master128]\ntube_clock = 18446744073709551620\n", "[master128]\nbus_jim_ram_mb = 4294967296\n"};

        for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++)
        {
            CHECK(bbc_config_parse(&c, bad[i], strlen(bad[i])) == 1);
        }
        CHECK(c.model[BBC_MODEL_B].ram_kb == 16);
    }
    {
        unsigned v = 7;

        CHECK(bbc_config_parse_uint("12", 12u, &v) == 0 && v == 12u);
        CHECK(bbc_config_parse_uint("12 ", 12u, &v) == 0);
        CHECK(bbc_config_parse_uint("13", 12u, &v) == -1);
        CHECK(bbc_config_parse_uint("", 12u, &v) == -1);
        CHECK(bbc_config_parse_uint("1 2", 12u, &v) == -1);
    }
}

static void test_board_build(void)
{
    bbc_config_t c;
    notes_t notes = {0, ""};
    bbc_config_io_t io = {&notes, fake_read, fake_note, NULL, 0, 0, NULL, NULL};
    bbc_machine_t *m = bbc_machine_create();
    bbc_config_model_t *b;

    bbc_config_defaults(&c);
    b = &c.model[BBC_MODEL_B];
    b->font_rom[0] = '\0';
    b->slot[14].kind = BBC_SLOT_EMPTY;
    strcpy(b->fitted[0].id, "ramamp");
    CHECK(bbc_config_build(&c, m, &io) == 0 && notes.notes == 0);

    /* A second board over the same banks is left out, and a ROM aimed at a
     * bank the board makes RAM is not loaded. */
    strcpy(b->fitted[1].id, "swr64");
    strcpy(b->slot[13].path, "half.rom");
    b->slot[13].kind = BBC_SLOT_ROM;
    CHECK(bbc_config_build(&c, m, &io) == 0 && notes.notes == 2);
    CHECK(strstr(notes.last, "half.rom not loaded") != NULL);
    bbc_machine_destroy(m);

    /* A board for another machine is dropped with a note. */
    m = bbc_machine_create();
    notes.notes = 0;
    memset(b->fitted, 0, sizeof(b->fitted));
    strcpy(c.model[BBC_MODEL_BPLUS].fitted[0].id, "ramamp");
    c.machine = BBC_MODEL_BPLUS;
    c.model[BBC_MODEL_BPLUS].font_rom[0] = '\0';
    CHECK(bbc_config_build(&c, m, &io) == 0 && notes.notes == 1);
    CHECK(strstr(notes.last, "not for this machine") != NULL);
    bbc_machine_destroy(m);
}

/* A battery-backed board starts from the file on the card kept for its set
 * of banks. */
static void test_nvram_build(void)
{
    bbc_config_t c;
    notes_t notes = {0, ""};
    bbc_config_io_t io = {&notes, fake_read, fake_note, NULL, 0, 0, NULL, NULL};
    bbc_machine_t *m = bbc_machine_create();
    bbc_config_model_t *b;
    uint8_t out[16384];

    bbc_config_defaults(&c);
    b = &c.model[BBC_MODEL_B];
    b->font_rom[0] = '\0';
    for (int i = 0; i < BBC_MACHINE_SLOT_COUNT; i++)
    {
        b->slot[i].kind = BBC_SLOT_EMPTY;
    }
    strcpy(b->fitted[0].id, "atpl");
    CHECK(bbc_config_build(&c, m, &io) == 0 && notes.notes == 0);
    CHECK(bbc_machine_nv_read(m, out, sizeof(out)) == sizeof(out));
    CHECK(out[0] == 0x5A && out[sizeof(out) - 1] == 0x5A);
    bbc_machine_destroy(m);

    /* Another board with battery banks has its own file: nothing is loaded
     * from the first board's. */
    m = bbc_machine_create();
    strcpy(b->fitted[0].id, "weromram");
    notes.notes = 0;
    CHECK(bbc_config_build(&c, m, &io) == 0 && notes.notes == 0);
    CHECK(bbc_machine_nv_banks(m) == 0x4000u);
    CHECK(bbc_machine_nv_read(m, out, sizeof(out)) == sizeof(out));
    CHECK(out[0] == 0 && out[sizeof(out) - 1] == 0);
    bbc_machine_destroy(m);

    bbc_config_nvram_path(BBC_MODEL_ELECTRON, 0x000Cu, 0x8000u, (char *)out,
                          sizeof(out));
    CHECK(strcmp((char *)out, "nvram/electron-000c.bin") == 0);
    /* An AQR in the same banks keeps its own file. */
    bbc_config_nvram_path(BBC_MODEL_ELECTRON, 0x000Cu, 0x48000u, (char *)out,
                          sizeof(out));
    CHECK(strcmp((char *)out, "nvram/electron-000c-48000.bin") == 0);
}

/* Electron cartridges need the Plus 1, take their sockets' banks from a
 * ROM aimed there, and load a ROM cartridge's image. */
static void test_cart_build(void)
{
    bbc_config_t c;
    notes_t notes = {0, ""};
    bbc_config_io_t io = {&notes, fake_read, fake_note, NULL, 0, 0, NULL, NULL};
    acorn_machine_t *m = acorn_machine_create(ACORN_ELECTRON);
    bbc_config_model_t *e;

    bbc_config_defaults(&c);
    c.machine = BBC_MODEL_ELECTRON;
    e = &c.model[BBC_MODEL_ELECTRON];
    strcpy(e->system_rom, "roms/OS12.ROM");
    e->expansions = 0;
    for (int i = 0; i < BBC_MACHINE_SLOT_COUNT; i++)
    {
        e->slot[i].kind = BBC_SLOT_EMPTY;
    }
    strcpy(e->cart[0].id, "emram32");
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0 && notes.notes == 1);
    CHECK(strstr(notes.last, "needs the Plus 1") != NULL);
    acorn_machine_destroy(m);

    m = acorn_machine_create(ACORN_ELECTRON);
    notes.notes = 0;
    e->expansions = ELK_EXP_PLUS1;
    strcpy(e->cart[1].id, "romcart");
    strcpy(e->cart[1].rom, "roms/BASIC2.ROM");
    strcpy(e->slot[3].path, "half.rom");
    e->slot[3].kind = BBC_SLOT_ROM;
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0 && notes.notes == 1);
    CHECK(strstr(notes.last, "slot 3 not loaded") != NULL);
    acorn_machine_destroy(m);

    /* An ABR has battery-backed RAM in both its banks. */
    m = acorn_machine_create(ACORN_ELECTRON);
    memset(e->cart, 0, sizeof(e->cart));
    strcpy(e->cart[0].id, "abr");
    e->slot[3].kind = BBC_SLOT_EMPTY;
    notes.notes = 0;
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0 && notes.notes == 0);
    CHECK(acorn_machine_nv_read(m, NULL, 0) == 2u * 16384u);
    acorn_machine_destroy(m);

    /* The ElkSD Plus 1 takes its ROM in the first bank; a second one is
     * refused. */
    m = acorn_machine_create(ACORN_ELECTRON);
    e->expansions = ELK_EXP_PLUS1;
    memset(e->fitted, 0, sizeof(e->fitted));
    memset(e->cart, 0, sizeof(e->cart));
    e->slot[13].kind = BBC_SLOT_EMPTY;
    strcpy(e->cart[0].id, "elksdp1");
    strcpy(e->cart[0].rom, "roms/BASIC2.ROM");
    strcpy(e->cart[1].id, "elksdp1");
    notes.notes = 0;
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0 && notes.notes == 1);
    CHECK(strstr(notes.last, "already fitted") != NULL ||
          strstr(notes.last, "not fitted") != NULL);
    acorn_machine_destroy(m);
    memset(e->cart, 0, sizeof(e->cart));

    /* An ElkSD64 holds banks 12 and 13, and cannot go with the Plus 1. */
    m = acorn_machine_create(ACORN_ELECTRON);
    memset(e->cart, 0, sizeof(e->cart));
    strcpy(e->fitted[0].id, "elksd64");
    strcpy(e->slot[13].path, "half.rom");
    e->slot[13].kind = BBC_SLOT_ROM;
    notes.notes = 0;
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0 && notes.notes == 1);
    CHECK(strstr(notes.last, "needs the Plus 1") == NULL);
    CHECK(strstr(notes.last, "not fitted") != NULL);
    acorn_machine_destroy(m);

    m = acorn_machine_create(ACORN_ELECTRON);
    e->expansions = 0;
    notes.notes = 0;
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0 && notes.notes == 1);
    CHECK(strstr(notes.last, "its bank is board RAM") != NULL);
    acorn_machine_destroy(m);

    /* An ElkSD128 powers on with bank 7 locked, and a RAM slot line for a
     * bank it provides does not undo that. */
    m = acorn_machine_create(ACORN_ELECTRON);
    strcpy(e->fitted[0].id, "elksd128");
    e->slot[13].kind = BBC_SLOT_EMPTY;
    e->slot[6].kind = BBC_SLOT_RAM;
    e->slot[7].kind = BBC_SLOT_RAM;
    notes.notes = 0;
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0 && notes.notes == 0);
    CHECK(elk_machine_slot_locked(acorn_machine_elk(m), 7));
    CHECK(!elk_machine_slot_locked(acorn_machine_elk(m), 6));
    acorn_machine_destroy(m);
    e->slot[6].kind = BBC_SLOT_EMPTY;
    e->slot[7].kind = BBC_SLOT_EMPTY;
}

/* The Master's cartridge slots hold banks 0,1 and 2,3 and take no Plus 1. */
static void test_master_cart_build(void)
{
    bbc_config_t c;
    notes_t notes = {0, ""};
    bbc_config_io_t io = {&notes, fake_read, fake_note, NULL, 0, 0, NULL, NULL};
    bbc_machine_t *m = bbc_machine_create();
    bbc_config_model_t *mm;

    bbc_config_defaults(&c);
    c.machine = BBC_MODEL_MASTER128;
    mm = &c.model[BBC_MODEL_MASTER128];
    strcpy(mm->system_rom, "roms/BPOS2.ROM");
    mm->font_rom[0] = '\0';
    for (int i = 0; i < BBC_MACHINE_SLOT_COUNT; i++)
    {
        mm->slot[i].kind = BBC_SLOT_EMPTY;
    }
    strcpy(mm->cart[0].id, "emram32");
    strcpy(mm->cart[1].id, "abr");
    strcpy(mm->slot[1].path, "half.rom");
    mm->slot[1].kind = BBC_SLOT_ROM;
    CHECK(bbc_config_build(&c, m, &io) == 0 && notes.notes == 1);
    CHECK(strstr(notes.last, "slot 1 not loaded") != NULL);
    CHECK(bbc_machine_nv_read(m, NULL, 0) == 2u * 16384u);
    bbc_machine_destroy(m);

    /* A ROM cartridge fills its two banks; a third cartridge has no slot. */
    m = bbc_machine_create();
    notes.notes = 0;
    memset(mm->cart, 0, sizeof(mm->cart));
    mm->slot[1].kind = BBC_SLOT_EMPTY;
    strcpy(mm->cart[1].id, "romcart");
    strcpy(mm->cart[1].rom, "roms/BASIC2.ROM");
    CHECK(bbc_config_build(&c, m, &io) == 0 && notes.notes == 0);
    bbc_machine_destroy(m);

    /* The MasterSD's MMFS image is RAM that a cold reset puts back. */
    m = bbc_machine_create();
    notes.notes = 0;
    memset(mm->cart, 0, sizeof(mm->cart));
    strcpy(mm->cart[0].id, "mastersd");
    strcpy(mm->cart[0].rom, "roms/BASIC2.ROM");
    CHECK(bbc_config_build(&c, m, &io) == 0 && notes.notes == 0);
    {
        uint8_t v = 0;
        uint8_t x = 0x01;

        CHECK(bbc_machine_peek(m, ACORN_SPACE_ROM, 0, 0x100, &v, 1) == 0 &&
              v == 0x42);
        CHECK(bbc_machine_poke(m, ACORN_SPACE_ROM, 0, 0x100, &x, 1) == 0);
        CHECK(bbc_machine_peek(m, ACORN_SPACE_ROM, 0, 0x100, &v, 1) == 0 &&
              v == 0x01);
        bbc_machine_reset(m, BBC_MACHINE_RESET_COLD);
        CHECK(bbc_machine_peek(m, ACORN_SPACE_ROM, 0, 0x100, &v, 1) == 0 &&
              v == 0x42);
    }
    bbc_machine_destroy(m);

    /* There is one MasterSD engine; a second cartridge is refused. */
    m = bbc_machine_create();
    notes.notes = 0;
    strcpy(mm->cart[1].id, "mastersd");
    CHECK(bbc_config_build(&c, m, &io) == 0 && notes.notes == 1);
    bbc_machine_destroy(m);
    memset(mm->cart[1].id, 0, sizeof(mm->cart[1].id));

    /* An image of the wrong size is refused with a note. */
    m = bbc_machine_create();
    notes.notes = 0;
    strcpy(mm->cart[0].rom, "half.rom");
    CHECK(bbc_config_build(&c, m, &io) == 0 && notes.notes == 1);
    bbc_machine_destroy(m);
}

static void test_boards(void)
{
    bbc_config_t c;
    bbc_config_t d;
    const bbc_config_model_t *b = &c.model[BBC_MODEL_B];
    const bbc_config_model_t *e = &c.model[BBC_MODEL_ELECTRON];
    const char *ini =
        "[modelb]\nboard1 = swr64\nboard2 = ramamp,wp\nboard3 = we32kram\n"
        "[electron]\nplus1 = on\ncart1 = abr,wp\ncart2 = romcart\n"
        "cart2_rom = ara.rom\n";

    bbc_config_defaults(&c);
    CHECK(bbc_config_parse(&c, ini, strlen(ini)) == 0);
    CHECK(strcmp(b->fitted[0].id, "swr64") == 0 && b->fitted[0].wp == 0);
    CHECK(strcmp(b->fitted[1].id, "ramamp") == 0 && b->fitted[1].wp == 1);
    CHECK(strcmp(e->cart[0].id, "abr") == 0 && e->cart[0].wp == 1);
    CHECK(strcmp(e->cart[1].rom, "ara.rom") == 0);

    CHECK(bbc_config_format(&c, text, sizeof(text)) > 0);
    CHECK(strstr(text, "board2 = ramamp,wp\n") != NULL);
    CHECK(strstr(text, "cart1 = abr,wp\n") != NULL);
    bbc_config_defaults(&d);
    CHECK(bbc_config_parse(&d, text, strlen(text)) == 0);
    CHECK(memcmp(&c, &d, sizeof(c)) == 0);

    /* Unknown boards, boards for another machine, a link a board does not
     * have and a cartridge in a board line are not understood. */
    CHECK(parse_text(&c, "[modelb]\nboard1 = nothing\n") == 1);
    CHECK(parse_text(&c, "[modelb]\nboard1 = abr\n") == 1);
    CHECK(parse_text(&c, "[modelb]\ncart1 = abr\n") == 1);
    CHECK(parse_text(&c, "[modelb]\nboard1 = swr64,wp\n") == 1);
    CHECK(parse_text(&c, "[master128]\ncart1 = abr\nboard1 = swr64\n") == 1);
    CHECK(parse_text(&c, "[modelb]\nboard5 = swr64\n") == 1);
}

static void test_net(void)
{
    bbc_config_t a;
    bbc_config_t b;
    uint8_t q[4];
    int n;

    bbc_config_defaults(&a);
    CHECK(a.net.remote == 1 && a.net.password[0] == '\0');
    CHECK(strcmp(a.net.hostname, "acorn") == 0 && a.net.ip[0] == '\0');
    n = bbc_config_format(&a, text, sizeof(text));
    CHECK(strstr(text, "remote = on") != NULL);
    CHECK(a.show_fps == 0 && strstr(text, "fps = off") != NULL);
    CHECK(strstr(text, "hostname = acorn") != NULL);
    CHECK(strcmp(a.rom_folder, "roms") == 0 && strstr(text, "rom_folder") == NULL);
    CHECK(strstr(text, "remote_password") == NULL && strstr(text, "ip =") == NULL);
    CHECK(a.net.link == BBC_LINK_AUTO && strstr(text, "link =") == NULL);

    a.net.remote = 1;
    a.show_fps = 1;
    strcpy(a.net.password, "12345678");
    strcpy(a.net.ip, "192.168.0.7");
    strcpy(a.net.netmask, "255.255.255.0");
    strcpy(a.net.gateway, "192.168.0.1");
    strcpy(a.net.dns, "8.8.8.8");
    strcpy(a.net.hostname, "beeb-1");
    a.net.link = BBC_LINK_WIFI;
    strcpy(a.rom_folder, "images/acorn");
    n = bbc_config_format(&a, text, sizeof(text));
    CHECK(n > 0);
    CHECK(strstr(text, "rom_folder = images/acorn") != NULL);
    bbc_config_defaults(&b);
    CHECK(bbc_config_parse(&b, text, (size_t)n) == 0);
    CHECK(memcmp(&a, &b, sizeof(a)) == 0);

    bbc_config_defaults(&b);
    CHECK(parse_text(&b, "remote = ON\nip = 010.1.2.3\n") == 0);
    CHECK(b.net.remote == 1 && strcmp(b.net.ip, "10.1.2.3") == 0);

    /* No remote line leaves it on; an explicit off turns it off. */
    bbc_config_defaults(&b);
    CHECK(parse_text(&b, "machine = modelb\n") == 0 && b.net.remote == 1);
    bbc_config_defaults(&b);
    CHECK(parse_text(&b, "remote = off\n") == 0 && b.net.remote == 0);
    CHECK(parse_text(&b, "ip =\n") == 0 && b.net.ip[0] == '\0');

    /* Bad values are not understood and change nothing. */
    bbc_config_defaults(&b);
    CHECK(parse_text(&b, "remote = maybe\n") == 1);
    CHECK(parse_text(&b, "fps = on\n") == 0 && b.show_fps == 1);
    n = bbc_config_format(&b, text, sizeof(text));
    CHECK(n > 0 && strstr(text, "fps = on") != NULL);
    CHECK(parse_text(&b, "fps = off\n") == 0 && b.show_fps == 0);
    CHECK(parse_text(&b, "fps = sometimes\n") == 1);
    CHECK(a.cpu_auto == 0 && strstr(text, "cpu_clock = maximum") != NULL);
    CHECK(parse_text(&b, "cpu_clock = Automatic\n") == 0 && b.cpu_auto == 1);
    n = bbc_config_format(&b, text, sizeof(text));
    CHECK(n > 0 && strstr(text, "cpu_clock = automatic") != NULL);
    CHECK(parse_text(&b, "cpu_clock = maximum\n") == 0 && b.cpu_auto == 0);
    CHECK(parse_text(&b, "cpu_clock = eco\n") == 1 && b.cpu_auto == 0);
    CHECK(a.picture == BBC_PICTURE_4_3 && strstr(text, "picture = 4:3"));
    for (int m = 0; m < BBC_PICTURE_COUNT; m++) {
        bbc_config_t c;
        char t2[4096];

        bbc_config_defaults(&c);
        c.picture = (bbc_picture_t)m;
        CHECK(bbc_config_format(&c, t2, sizeof(t2)) > 0);
        CHECK(parse_text(&b, t2) == 0 && b.picture == c.picture);
    }
    CHECK(parse_text(&b, "picture = STRETCH\n") == 0 &&
          b.picture == BBC_PICTURE_STRETCH);
    CHECK(parse_text(&b, "picture = wide\n") == 1);
    CHECK(a.display == BBC_DISPLAY_GENERIC && strstr(text, "display_type = generic"));
    for (int m = 0; m < BBC_DISPLAY_COUNT; m++) {
        bbc_config_t c;
        char t2[4096];

        bbc_config_defaults(&c);
        c.display = (bbc_display_t)m;
        CHECK(bbc_config_format(&c, t2, sizeof(t2)) > 0);
        CHECK(parse_text(&b, t2) == 0 && b.display == c.display);
    }
    CHECK(parse_text(&b, "display_type = heavy\n") == 1);
    /* The old key is not mapped: it is an unknown key, listed as a problem,
     * and the display type stays at its default. */
    {
        bbc_config_t d;
        bad_log_t l;
        const char *old = "scanlines = light\n";

        memset(&l, 0, sizeof(l));
        bbc_config_defaults(&d);
        CHECK(bbc_config_parse_ex(&d, old, strlen(old), bad_note, &l) == 1);
        CHECK(l.n == 1 && l.why[0] == BBC_PROB_INI_KEY_UNKNOWN);
        CHECK(d.display == BBC_DISPLAY_GENERIC);
    }
    /* On by default. */
    CHECK(a.statusbar == BBC_STATUSBAR_ON && strstr(text, "statusbar = on"));
    for (int m = 0; m < BBC_STATUSBAR_COUNT; m++) {
        bbc_config_t c;
        char t2[4096];

        bbc_config_defaults(&c);
        c.statusbar = (bbc_statusbar_mode_t)m;
        CHECK(bbc_config_format(&c, t2, sizeof(t2)) > 0);
        CHECK(parse_text(&b, t2) == 0 && b.statusbar == c.statusbar);
    }
    {
        bbc_config_t c;
        char t2[4096];

        /* "off" is read and written back. */
        bbc_config_defaults(&c);
        CHECK(parse_text(&c, "statusbar = off\n") == 0 &&
              c.statusbar == BBC_STATUSBAR_OFF);
        CHECK(bbc_config_format(&c, t2, sizeof(t2)) > 0 &&
              strstr(t2, "statusbar = off") != NULL);
        bbc_config_defaults(&c);
        CHECK(parse_text(&c, "statusbar = nope\n") == 1 &&
              c.statusbar == BBC_STATUSBAR_ON);
    }
    CHECK(parse_text(&b, "statusbar = ACTIVITY\n") == 0 &&
          b.statusbar == BBC_STATUSBAR_ACTIVITY);
    CHECK(parse_text(&b, "statusbar = always\n") == 1);
    CHECK(a.host == BBC_HOST_UNKNOWN && !strstr(text, "host ="));
    {
        bbc_config_t c;
        char t2[4096];

        bbc_config_defaults(&c);
        c.host = BBC_HOST_PI3;
        CHECK(bbc_config_format(&c, t2, sizeof(t2)) > 0);
        CHECK(strstr(t2, "host = pi3"));
        CHECK(parse_text(&b, t2) == 0 && b.host == BBC_HOST_PI3);
    }
    CHECK(parse_text(&b, "host = pi9\n") == 1);
    CHECK(parse_text(&b, "host = detected\n") == 0 && b.host == BBC_HOST_UNKNOWN);
    {
        /* A board that cannot hold stretch uses 4:3 and leaves what the card
         * asked for as it was. */
        bbc_config_t c;
        bbc_host_t weak;
        bbc_picture_t p;
        bbc_display_t s;
        bbc_statusbar_mode_t b;
        char t2[4096];

        bbc_config_defaults(&c);
        CHECK(parse_text(&c, "picture = stretch\ndisplay_type = rgb_strong\n") == 0);
        bbc_host_make(&weak, BBC_HOST_ZERO2W, 0);
        bbc_cost_effective(&weak, c.picture, c.display, c.statusbar, &p, &s,
                           &b);
        CHECK(p == BBC_PICTURE_4_3 && s == BBC_DISPLAY_GENERIC);
        CHECK(c.picture == BBC_PICTURE_STRETCH &&
              c.display == BBC_DISPLAY_RGB_STRONG);
        CHECK(bbc_config_format(&c, t2, sizeof(t2)) > 0);
        CHECK(strstr(t2, "picture = stretch") && strstr(t2, "display_type = rgb_strong"));
    }
    /* The old overlay switch is read and dropped. */
    CHECK(strstr(text, "keyboard") == NULL);
    CHECK(parse_text(&b, "keyboard = on\n") == 0);
    CHECK(parse_text(&b, "keyboard = maybe\n") == 1);
    {
        bbc_config_t c;
        char t2[4096];

        bbc_config_defaults(&c);
        CHECK(!bbc_config_autoboot(&c, BBC_MODEL_B) && strstr(text, "autoboot = off"));
        CHECK(parse_text(&c, "autoboot = on\n[master128]\nautoboot = off\n") == 0);
        CHECK(bbc_config_autoboot(&c, BBC_MODEL_B));
        CHECK(!bbc_config_autoboot(&c, BBC_MODEL_MASTER128));
        CHECK(bbc_config_format(&c, t2, sizeof(t2)) > 0);
        CHECK(parse_text(&b, t2) == 0 && bbc_config_autoboot(&b, BBC_MODEL_BPLUS) &&
              !bbc_config_autoboot(&b, BBC_MODEL_MASTER128));
        CHECK(parse_text(&c, "autoboot = maybe\n") == 1);
        /* Key ghosting is off unless the file turns it on. */
        CHECK(c.key_ghosting == 0 && strstr(text, "key_ghosting = off"));
        CHECK(parse_text(&c, "key_ghosting = on\n") == 0 && c.key_ghosting == 1);
        CHECK(bbc_config_format(&c, t2, sizeof(t2)) > 0 &&
              strstr(t2, "key_ghosting = on"));
        CHECK(parse_text(&b, t2) == 0 && b.key_ghosting == 1);
        CHECK(parse_text(&c, "key_ghosting = maybe\n") == 1);
    }
    CHECK(a.tape[0] == '\0' && strstr(text, "tape =") == NULL);
    CHECK(parse_text(&b, "tape = software/tapes/game.txt\n") == 0 &&
          strcmp(b.tape, "software/tapes/game.txt") == 0);
    {
        bbc_config_t c;
        char t2[4096];

        bbc_config_defaults(&c);
        strcpy(c.tape, "software/tapes/a b.txt");
        CHECK(bbc_config_format(&c, t2, sizeof(t2)) > 0);
        CHECK(parse_text(&b, t2) == 0 && strcmp(b.tape, c.tape) == 0);
    }
    /* Notice levels: defaults are not written, changes round-trip. */
    CHECK(strstr(text, "notice.") == NULL);
    {
        bbc_config_t c;
        char t2[4096];

        bbc_config_defaults(&c);
        CHECK(c.notice.level[BBC_NOTICE_VIEWER] == BBC_NOTICE_SHOW);
        CHECK(c.notice.level[BBC_NOTICE_TIMING] == BBC_NOTICE_LOG);
        bbc_notice_set(&c.notice, BBC_NOTICE_VIEWER, BBC_NOTICE_QUIET);
        bbc_notice_set(&c.notice, BBC_NOTICE_MENU, BBC_NOTICE_SHOW);
        CHECK(bbc_config_format(&c, t2, sizeof(t2)) > 0);
        CHECK(strstr(t2, "notice.viewer = quiet") != NULL);
        CHECK(strstr(t2, "notice.menu = show") != NULL);
        CHECK(strstr(t2, "notice.disc") == NULL);
        CHECK(parse_text(&b, t2) == 0);
        CHECK(memcmp(&b.notice, &c.notice, sizeof(b.notice)) == 0);
    }
    CHECK(parse_text(&b, "notice.viewer = loud\n") == 1);
    CHECK(parse_text(&b, "notice.gizmo = show\n") == 1);
    CHECK(parse_text(&b, "notice.error = quiet\n") == 1);
    CHECK(parse_text(&b, "notice.error = show\n") == 0);
    CHECK(b.notice.level[BBC_NOTICE_ERROR] == BBC_NOTICE_SHOW);
    CHECK(parse_text(&b, "remote_password = 123456789\n") == 1);
    CHECK(parse_text(&b, "ip = 1.2.3\n") == 1);
    /* The control port is off until switched on, and wants a real password. */
    CHECK(b.control.on == 0 && b.control.open == 0);
    CHECK(parse_text(&b, "control_password = short\n") == 1);
    CHECK(parse_text(&b, "control_password = long-enough\n") == 0 &&
          strcmp(b.control.password, "long-enough") == 0);
    CHECK(parse_text(&b, "control = on\n") == 0 && b.control.on == 1);
    n = bbc_config_format(&b, text, sizeof(text));
    CHECK(n > 0 && strstr(text, "control = on") != NULL &&
          strstr(text, "control_password = long-enough") != NULL &&
          strstr(text, "control_firmware") == NULL);
    /* The eviction time is whole seconds, 5 to 3600, 30 by default. */
    CHECK(b.control.evict_seconds == 30);
    CHECK(strstr(text, "control_evict_seconds") == NULL);
    CHECK(parse_text(&b, "control_evict_seconds = 90\n") == 0 &&
          b.control.evict_seconds == 90);
    n = bbc_config_format(&b, text, sizeof(text));
    CHECK(n > 0 && strstr(text, "control_evict_seconds = 90\n") != NULL);
    CHECK(parse_text(&b, "control_evict_seconds = 4\n") == 1 &&
          b.control.evict_seconds == 90);
    CHECK(parse_text(&b, "control_evict_seconds = 3601\n") == 1);
    CHECK(parse_text(&b, "control_evict_seconds = 5s\n") == 1);
    CHECK(parse_text(&b, "control_evict_seconds = -5\n") == 1);
    CHECK(parse_text(&b, "control_evict_seconds =\n") == 1);
    CHECK(parse_text(&b, "control_evict_seconds = 5\n") == 0 &&
          b.control.evict_seconds == 5);
    CHECK(parse_text(&b, "control_evict_seconds = 3600\n") == 0 &&
          b.control.evict_seconds == 3600);
    n = bbc_config_format(&b, text, sizeof(text));
    CHECK(n > 0 && strstr(text, "control_evict_seconds = 3600\n") != NULL);
    CHECK(parse_text(&b, "control_evict_seconds = 30\n") == 0);
    n = bbc_config_format(&b, text, sizeof(text));
    CHECK(n > 0 && strstr(text, "control_evict_seconds") == NULL);
    CHECK(parse_text(&b, "control = maybe\n") == 1);
    CHECK(parse_text(&b, "control = off\ncontrol_password =\n") == 0 &&
          b.control.on == 0 && b.control.password[0] == '\0');
    CHECK(parse_text(&b, "ip = 1.2.3.256\n") == 1);
    CHECK(parse_text(&b, "ip = 1.2.3.4.5\n") == 1);
    CHECK(parse_text(&b, "dns = a.b.c.d\n") == 1);
    CHECK(parse_text(&b, "link = Ethernet\n") == 0 &&
          b.net.link == BBC_LINK_ETHERNET);
    CHECK(parse_text(&b, "link = wifi\n") == 0 && b.net.link == BBC_LINK_WIFI);
    CHECK(parse_text(&b, "link = auto\n") == 0 && b.net.link == BBC_LINK_AUTO);
    CHECK(parse_text(&b, "link = cable\n") == 1 && b.net.link == BBC_LINK_AUTO);
    CHECK(a.net.wait == 0 && a.net.wait_timeout == 20);
    CHECK(strstr(text, "net_wait") == NULL);
    CHECK(parse_text(&b, "net_wait = on\nnet_wait_timeout = 45\n") == 0 &&
          b.net.wait == 1 && b.net.wait_timeout == 45);
    n = bbc_config_format(&b, text, sizeof(text));
    CHECK(strstr(text, "net_wait = on") != NULL && strstr(text, "net_wait_timeout = 45") != NULL);
    CHECK(parse_text(&b, "net_wait_timeout = 0\n") == 1 && b.net.wait_timeout == 45);
    CHECK(parse_text(&b, "net_wait_timeout = 121\n") == 1 && b.net.wait_timeout == 45);
    CHECK(parse_text(&b, "net_wait_timeout = 12s\n") == 1 && b.net.wait_timeout == 45);
    CHECK(parse_text(&b, "net_wait_timeout = 999999999999\n") == 1);
    CHECK(parse_text(&b, "net_wait_timeout = 120\n") == 0 && b.net.wait_timeout == 120);
    CHECK(parse_text(&b, "net_wait = maybe\n") == 1);
    CHECK(parse_text(&b, "hostname = my_box\n") == 1);
    CHECK(parse_text(&b, "hostname =\n") == 1);
    CHECK(parse_text(&b, "hostname = 123456789012345678901234567890123\n") == 1);
    CHECK(b.net.remote == 1 && b.net.ip[0] == '\0' &&
          strcmp(b.net.hostname, "acorn") == 0);
    CHECK(parse_text(&b, "hostname = aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n") == 0);

    CHECK(bbc_config_parse_ip("0.0.0.0", q) == 0 && q[0] == 0);
    CHECK(bbc_config_parse_ip("1.2.3.4", q) == 0 && q[3] == 4);
    CHECK(bbc_config_parse_ip("1..3.4", q) == -1);
    CHECK(bbc_config_parse_ip("", q) == -1);
}

/* A change of RAM size or of the Plus 1 takes out what no longer fits. */
static void test_drop_unfit(void)
{
    bbc_config_t c;
    bbc_config_model_t *bp = &c.model[BBC_MODEL_BPLUS];
    bbc_config_model_t *e = &c.model[BBC_MODEL_ELECTRON];

    bbc_config_defaults(&c);
    strcpy(bp->fitted[0].id, "mr4300");
    CHECK(bbc_config_drop_unfit(bp, BBC_MODEL_BPLUS) == 0);
    bbc_config_set_ram_kb(bp, BBC_MODEL_BPLUS, 128);
    CHECK(bbc_config_drop_unfit(bp, BBC_MODEL_BPLUS) == 1 &&
          bp->fitted[0].id[0] == '\0');

    e->expansions = ELK_EXP_PLUS1;
    strcpy(e->cart[1].id, "abr");
    e->cart[1].wp = 1;
    CHECK(bbc_config_drop_unfit(e, BBC_MODEL_ELECTRON) == 0);
    e->expansions = 0;
    CHECK(bbc_config_drop_unfit(e, BBC_MODEL_ELECTRON) == 1 &&
          e->cart[1].id[0] == '\0' && e->cart[1].wp == 0);
}

static void test_slot_rule_for(void)
{
    bbc_config_t c;
    bbc_config_model_t *e = &c.model[BBC_MODEL_ELECTRON];
    bbc_config_model_t *bp = &c.model[BBC_MODEL_BPLUS];
    bbc_config_model_t *ma = &c.model[BBC_MODEL_MASTER128];
    bbc_config_model_t *b = &c.model[BBC_MODEL_B];
    const char *why = NULL;

    bbc_config_defaults(&c);
    CHECK(bbc_config_slot_rule_for(e, BBC_MODEL_ELECTRON, 3, &why) ==
              BBC_SLOT_RULE_LOCKED &&
          strcmp(why, "no cartridge") == 0);
    CHECK(bbc_config_slot_rule_for(e, BBC_MODEL_ELECTRON, 13, &why) ==
              BBC_SLOT_RULE_OK &&
          why == NULL);
    e->expansions = ELK_EXP_PLUS1;
    strcpy(e->cart[0].id, "emram32");
    CHECK(bbc_config_slot_rule_for(e, BBC_MODEL_ELECTRON, 2, &why) ==
              BBC_SLOT_RULE_LOCKED &&
          strcmp(why, "cartridge") == 0);
    CHECK(bbc_config_slot_rule_for(e, BBC_MODEL_ELECTRON, 1, &why) ==
              BBC_SLOT_RULE_LOCKED &&
          strcmp(why, "no cartridge") == 0);
    CHECK(bbc_config_slot_rule_for(bp, BBC_MODEL_BPLUS, 0, &why) ==
              BBC_SLOT_RULE_LOCKED &&
          strcmp(why, "no socket") == 0);
    bbc_config_set_ram_kb(bp, BBC_MODEL_BPLUS, 128);
    CHECK(bbc_config_slot_rule_for(bp, BBC_MODEL_BPLUS, 0, &why) ==
          BBC_SLOT_RULE_OK);
    CHECK(bbc_config_slot_rule_for(ma, BBC_MODEL_MASTER128, 0, &why) ==
          BBC_SLOT_RULE_LOCKED);
    strcpy(ma->cart[1].id, "abr");
    CHECK(bbc_config_slot_rule_for(ma, BBC_MODEL_MASTER128, 3, &why) ==
          BBC_SLOT_RULE_LOCKED);
    CHECK(bbc_config_slot_rule_for(ma, BBC_MODEL_MASTER128, 8, &why) ==
          BBC_SLOT_RULE_OK);
    strcpy(b->fitted[0].id, "ramamp");
    CHECK(bbc_config_slot_rule_for(b, BBC_MODEL_B, 10, &why) ==
              BBC_SLOT_RULE_LOCKED &&
          strcmp(why, "board RAM") == 0);
    CHECK(bbc_config_slot_rule_for(b, BBC_MODEL_B, 15, &why) ==
          BBC_SLOT_RULE_OK);
}

static void test_slot_check(void)
{
    bbc_config_t c;
    bbc_config_model_t *b = &c.model[BBC_MODEL_B];
    bbc_config_model_t *bp = &c.model[BBC_MODEL_BPLUS];
    bbc_config_model_t *e = &c.model[BBC_MODEL_ELECTRON];
    bbc_slot_image_t pair = {1};
    bbc_slot_image_t one = {0};
    const char *why = NULL;

    bbc_config_defaults(&c);
    /* With no image the check is the slot rule. */
    for (int slot = 0; slot < 16; slot++)
    {
        const char *w = NULL;
        CHECK(bbc_config_slot_check(b, BBC_MODEL_B, slot, NULL, 0u, &why) ==
              bbc_config_slot_rule_for(b, BBC_MODEL_B, slot, &w));
        CHECK(why == w);
    }
    /* A 32K image needs an even slot and the one above it. */
    CHECK(bbc_config_slot_check(b, BBC_MODEL_B, 4, &pair, 0u, &why) ==
          BBC_SLOT_RULE_OK);
    CHECK(bbc_config_slot_check(b, BBC_MODEL_B, 5, &pair, 0u, &why) ==
              BBC_SLOT_RULE_LOCKED &&
          strstr(why, "lower slot") != NULL);
    CHECK(bbc_config_slot_check(b, BBC_MODEL_B, 5, &one, 0u, &why) ==
          BBC_SLOT_RULE_OK);
    strcpy(b->fitted[0].id, "ramamp");
    CHECK(bbc_config_slot_check(b, BBC_MODEL_B, 9, &pair, 0u, &why) ==
              BBC_SLOT_RULE_LOCKED &&
          strstr(why, "lower slot") != NULL);
    CHECK(bbc_config_slot_check(b, BBC_MODEL_B, 12, &pair, 0u, &why) ==
              BBC_SLOT_RULE_LOCKED &&
          strstr(why, "beside") != NULL);
    /* The B+'s 32K system ROM holds BASIC in slot 15. */
    CHECK(bbc_config_slot_check(bp, BBC_MODEL_BPLUS, 15, NULL, 0x8000u,
                                &why) == BBC_SLOT_RULE_LOCKED &&
          strstr(why, "BASIC") != NULL);
    CHECK(bbc_config_slot_check(bp, BBC_MODEL_BPLUS, 15, NULL, 0x4000u,
                                &why) == BBC_SLOT_RULE_OK);
    CHECK(bbc_config_slot_check(bp, BBC_MODEL_BPLUS, 14, NULL, 0x8000u,
                                &why) == BBC_SLOT_RULE_OK);
    /* The Master's cartridge banks and 32K pairs. */
    {
        bbc_config_model_t *ma = &c.model[BBC_MODEL_MASTER128];

        CHECK(bbc_config_slot_check(ma, BBC_MODEL_MASTER128, 0, &one, 0u,
                                    &why) == BBC_SLOT_RULE_LOCKED);
        strcpy(ma->cart[0].id, "aqr");
        CHECK(bbc_config_slot_check(ma, BBC_MODEL_MASTER128, 1, &one, 0u,
                                    &why) == BBC_SLOT_RULE_LOCKED &&
              strcmp(why, "cartridge") == 0);
        CHECK(bbc_config_slot_check(ma, BBC_MODEL_MASTER128, 2, &one, 0u,
                                    &why) == BBC_SLOT_RULE_LOCKED);
        CHECK(bbc_config_slot_check(ma, BBC_MODEL_MASTER128, 8, &pair, 0u,
                                    &why) == BBC_SLOT_RULE_OK);
        CHECK(bbc_config_slot_check(ma, BBC_MODEL_MASTER128, 9, &pair, 0u,
                                    &why) == BBC_SLOT_RULE_LOCKED);
    }
    /* The Electron's banks 8 and 9 never take anything; 10 and 11 only ROM. */
    CHECK(bbc_config_slot_check(e, BBC_MODEL_ELECTRON, 8, &one, 0u, &why) ==
          BBC_SLOT_RULE_LOCKED);
    CHECK(bbc_config_slot_check(e, BBC_MODEL_ELECTRON, 10, &one, 0u, &why) ==
          BBC_SLOT_RULE_ROM_ONLY);
}

static void test_slot_rules(void)
{
    for (int slot = 0; slot < BBC_MACHINE_SLOT_COUNT; slot++) {
        CHECK(bbc_config_slot_rule(BBC_MODEL_B, slot) == BBC_SLOT_RULE_OK);
        CHECK(bbc_config_slot_rule(BBC_MODEL_BPLUS, slot) == BBC_SLOT_RULE_OK);
        CHECK(bbc_config_slot_label(BBC_MODEL_B, slot) == NULL);
    }
    CHECK(bbc_config_slot_rule(BBC_MODEL_ELECTRON, 8) == BBC_SLOT_RULE_LOCKED);
    CHECK(bbc_config_slot_rule(BBC_MODEL_ELECTRON, 9) == BBC_SLOT_RULE_LOCKED);
    CHECK(bbc_config_slot_rule(BBC_MODEL_ELECTRON, 10) == BBC_SLOT_RULE_ROM_ONLY);
    CHECK(bbc_config_slot_rule(BBC_MODEL_ELECTRON, 11) == BBC_SLOT_RULE_ROM_ONLY);
    CHECK(bbc_config_slot_rule(BBC_MODEL_ELECTRON, 12) == BBC_SLOT_RULE_OK);
    CHECK(bbc_config_slot_rule(BBC_MODEL_ELECTRON, 15) == BBC_SLOT_RULE_OK);
    CHECK(bbc_config_slot_rule(BBC_MODEL_ELECTRON, 0) == BBC_SLOT_RULE_OK);
    CHECK(strcmp(bbc_config_slot_label(BBC_MODEL_ELECTRON, 12), "Plus 1") == 0);
    CHECK(bbc_config_slot_label(BBC_MODEL_ELECTRON, 13) == NULL);
    CHECK(bbc_config_slot_rule(BBC_MODEL_MASTER128, 0) == BBC_SLOT_RULE_OK);
    CHECK(bbc_config_slot_rule(BBC_MODEL_MASTER128, 4) == BBC_SLOT_RULE_OK);
    CHECK(bbc_config_slot_rule(BBC_MODEL_MASTER128, 8) == BBC_SLOT_RULE_OK);
    CHECK(bbc_config_slot_rule(BBC_MODEL_MASTER128, 9) == BBC_SLOT_RULE_BUILTIN);
    CHECK(bbc_config_slot_rule(BBC_MODEL_MASTER128, 15) == BBC_SLOT_RULE_BUILTIN);
}

/* A second processor is saved, read back and fitted from its client ROM, and
 * left out with a note when it cannot be. */
static void test_tube(void)
{
    bbc_config_t a, b;
    notes_t notes = {0, ""};
    bbc_config_io_t io = {&notes, fake_read, fake_note, NULL, 0, 0, NULL, NULL};
    bbc_host_t pi3;
    bbc_config_model_t *mm;
    acorn_machine_t *m;
    char text[8192];
    int n;

    bbc_config_defaults(&a);
    CHECK(strstr((bbc_config_format(&a, text, sizeof(text)), text), "tube") ==
          NULL);
    a.machine = BBC_MODEL_MASTER128;
    mm = &a.model[BBC_MODEL_MASTER128];
    strcpy(mm->tube, "65c02");
    mm->tube_mhz = 8;
    mm->tube_external = 1;
    strcpy(mm->tube_rom, "roms/Tube.rom");
    mm->jim_ram_mb = 4;
    mm->music5000 = 1;
    mm->music5000_gain = 9;
    mm->beebsid = 1;
    mm->amx_mouse = 1;
    mm->overclock = BBC_OVERCLOCK_4X;
    a.model[BBC_MODEL_ELECTRON].overclock = BBC_OVERCLOCK_MAX;
    a.fastfwd = BBC_FASTFWD_UNLIMITED;
    a.model[BBC_MODEL_ELECTRON].ap5_narrow = 1;
    n = bbc_config_format(&a, text, sizeof(text));
    CHECK(n > 0);
    bbc_config_defaults(&b);
    CHECK(bbc_config_parse(&b, text, (size_t)n) == 0);
    CHECK(strcmp(b.model[BBC_MODEL_MASTER128].tube, "65c02") == 0);
    CHECK(b.model[BBC_MODEL_MASTER128].tube_mhz == 8u);
    CHECK(b.model[BBC_MODEL_MASTER128].tube_external == 1);
    CHECK(strcmp(b.model[BBC_MODEL_MASTER128].tube_rom, "roms/Tube.rom") == 0);
    CHECK(b.model[BBC_MODEL_MASTER128].jim_ram_mb == 4u);
    CHECK(b.model[BBC_MODEL_MASTER128].music5000 == 1 &&
          b.model[BBC_MODEL_MASTER128].music5000_gain == 9u);
    CHECK(b.model[BBC_MODEL_MASTER128].beebsid == 1);
    CHECK(b.model[BBC_MODEL_MASTER128].amx_mouse == 1);
    CHECK(b.model[BBC_MODEL_B].amx_mouse == 0);
    CHECK(bbc_config_parse(&b, "[master128]\nuser_port = none\n", 29) == 0);
    CHECK(b.model[BBC_MODEL_MASTER128].amx_mouse == 0);
    CHECK(bbc_config_parse(&b, "[master128]\nuser_port = paddle\n", 31) == 1);
    CHECK(b.model[BBC_MODEL_MASTER128].overclock == BBC_OVERCLOCK_4X);
    CHECK(b.model[BBC_MODEL_ELECTRON].overclock == BBC_OVERCLOCK_MAX);
    CHECK(b.model[BBC_MODEL_B].overclock == BBC_OVERCLOCK_OFF);
    CHECK(b.fastfwd == BBC_FASTFWD_UNLIMITED);
    CHECK(bbc_config_parse(&b, "[modelb]\noverclock = 128x\n", 26) == 1);
    CHECK(bbc_config_parse(&b, "[modelb]\noverclock = 16x\n", 25) == 0);
    CHECK(b.model[BBC_MODEL_B].overclock == BBC_OVERCLOCK_16X);
    CHECK(bbc_config_parse(&b, "[modelb]\noverclock = 64x\n", 25) == 0);
    CHECK(b.model[BBC_MODEL_B].overclock == BBC_OVERCLOCK_64X);
    CHECK(bbc_config_parse(&b, "fastfwd = 3x\n", 13) == 1);
    CHECK(bbc_config_parse(&b, "[modelb]\noverclock = off\n", 25) == 0);
    CHECK(b.model[BBC_MODEL_B].overclock == BBC_OVERCLOCK_OFF);
    CHECK(bbc_config_parse(&b, "[master128]\nmusic5000_gain = 300\n", 33) == 1);
    CHECK(b.model[BBC_MODEL_ELECTRON].ap5_narrow == 1);
    CHECK(bbc_config_parse(&b, "[master128]\nbus_jim_ram_mb = 17\n", 32) == 1);
    CHECK(bbc_config_parse(&b, "[electron]\nap5_bus = sideways\n", 30) == 1);
    CHECK(bbc_config_parse(&b, "[master128]\ntube = nothing\n", 27) == 1);
    CHECK(bbc_config_parse(&b, "[master128]\ntube = none\n", 24) == 0);
    CHECK(b.model[BBC_MODEL_MASTER128].tube[0] == '\0');

    strcpy(mm->system_rom, "roms/BPOS2.ROM");
    mm->font_rom[0] = '\0';
    m = acorn_machine_create(ACORN_BBC);
    CHECK(bbc_config_build_acorn(&a, m, &io) == 0);
    CHECK(acorn_machine_tube(m) != NULL);
    CHECK(acorn_machine_overclock(m) == 4u);
    acorn_machine_destroy(m);

    /* A Pi 3 cannot hold the 8 MHz part: it is noted and left out. */
    bbc_host_make(&pi3, BBC_HOST_PI3, 0);
    io.host = &pi3;
    mm->overclock = BBC_OVERCLOCK_OFF;
    m = acorn_machine_create(ACORN_BBC);
    CHECK(bbc_config_build_acorn(&a, m, &io) == 0 && notes.notes == 1);
    CHECK(strstr(notes.last, "not fitted") != NULL);
    CHECK(acorn_machine_tube(m) == NULL);
    acorn_machine_destroy(m);

    /* 4x asked: a Pi 3 runs 2x, which takes the room the add-ons need, and
     * off beside options that leave 2x no room. */
    mm->overclock = BBC_OVERCLOCK_4X;
    m = acorn_machine_create(ACORN_BBC);
    CHECK(bbc_config_build_acorn(&a, m, &io) == 0);
    CHECK(acorn_machine_overclock(m) == 2u);
    acorn_machine_destroy(m);
    {
        unsigned held_k = io.core0_extra_k;

        io.core0_extra_k = 3000u;
        m = acorn_machine_create(ACORN_BBC);
        CHECK(bbc_config_build_acorn(&a, m, &io) == 0);
        CHECK(acorn_machine_overclock(m) == 1u);
        acorn_machine_destroy(m);
        io.core0_extra_k = held_k;
    }
    mm->overclock = BBC_OVERCLOCK_OFF;

    /* The mouse is held back where the board cannot hold the sliced field. */
    mm->amx_mouse = 1;
    m = acorn_machine_create(ACORN_BBC);
    CHECK(bbc_config_build_acorn(&a, m, &io) == 0);
    CHECK(acorn_machine_has_mouse(m) == 1);
    acorn_machine_destroy(m);
    {
        bbc_host_t zero;
        bbc_config_model_t saved = *mm;

        mm->tube[0] = '\0';
        mm->beebsid = 0;
        mm->music5000 = 0;
        mm->jim_ram_mb = 0;
        bbc_host_make(&zero, BBC_HOST_ZERO2W, 0);
        io.host = &zero;
        notes.notes = 0;
        m = acorn_machine_create(ACORN_BBC);
        CHECK(bbc_config_build_acorn(&a, m, &io) == 0);
        CHECK(acorn_machine_has_mouse(m) == 0);
        CHECK(notes.notes >= 1 && strstr(notes.last, "AMX mouse") != NULL);
        acorn_machine_destroy(m);
        io.host = &pi3;
        *mm = saved;
    }
    mm->amx_mouse = 0;

    /* With a core to spare the 3 MHz part fits a Pi 3, in own mode; the 8 MHz
     * part still does not. */
    notes.notes = 0;
    io.own_core = 1;
    mm->tube_mhz = 0;
    m = acorn_machine_create(ACORN_BBC);
    CHECK(bbc_config_build_acorn(&a, m, &io) == 0);
    CHECK(acorn_machine_tube(m) != NULL);
    CHECK(acorn_machine_tube(m) != NULL && acorn_machine_tube(m)->mode == TUBE_RUN_OWN);
    acorn_machine_destroy(m);
    io.own_core = 0;
    mm->tube_mhz = 8;

    /* No client ROM: noted and left out. */
    notes.notes = 0;
    io.host = NULL;
    mm->tube_rom[0] = '\0';
    m = acorn_machine_create(ACORN_BBC);
    CHECK(bbc_config_build_acorn(&a, m, &io) == 0 && notes.notes == 1);
    CHECK(acorn_machine_tube(m) == NULL);
    acorn_machine_destroy(m);
}

/* The Electron's Tube needs the host code in the ROM in the Plus 1 slot. */
static void test_electron_tube(void)
{
    bbc_config_t c;
    notes_t notes = {0, ""};
    bbc_config_io_t io = {&notes, fake_read, fake_note, NULL, 0, 0, NULL, NULL};
    bbc_config_model_t *e;
    acorn_machine_t *m;

    bbc_config_defaults(&c);
    c.machine = BBC_MODEL_ELECTRON;
    e = &c.model[BBC_MODEL_ELECTRON];
    strcpy(e->system_rom, "roms/OS12.ROM");
    e->expansions = ELK_EXP_AP5;
    for (int i = 0; i < BBC_MACHINE_SLOT_COUNT; i++)
    {
        e->slot[i].kind = BBC_SLOT_EMPTY;
    }
    strcpy(e->tube, "65c02");
    strcpy(e->tube_rom, "roms/Tube.rom");
    m = acorn_machine_create(ACORN_ELECTRON);
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0);
    CHECK(notes.notes == 1 && strstr(notes.last, "no Tube host ROM") != NULL);
    CHECK(acorn_machine_tube(m) == NULL);
    acorn_machine_destroy(m);

    notes.notes = 0;
    e->slot[12].kind = BBC_SLOT_ROM;
    strcpy(e->slot[12].path, "roms/host.rom");
    m = acorn_machine_create(ACORN_ELECTRON);
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0);
    CHECK(acorn_machine_tube(m) != NULL);
    acorn_machine_destroy(m);
}

static int slot_is_adfs(acorn_machine_t *m, int slot)
{
    uint8_t b[4];

    return acorn_machine_peek(m, ACORN_SPACE_ROM, slot, 9, b, 4) == 0 &&
           memcmp(b, "ADFS", 4) == 0;
}

static uint8_t *no_adfs_read(void *context, const char *path, size_t *size)
{
    return strcmp(path, "ELKADFS.ROM") == 0 ? NULL
                                            : fake_read(context, path, size);
}

/* The Plus 3 brings its own ADFS ROM unless a slot already holds one. */
static void test_plus3_rom(void)
{
    bbc_config_t c;
    notes_t notes = {0, ""};
    bbc_config_io_t io = {&notes, fake_read, fake_note, NULL, 0, 0, NULL, NULL};
    bbc_config_model_t *e;
    acorn_machine_t *m;

    bbc_config_defaults(&c);
    c.machine = BBC_MODEL_ELECTRON;
    e = &c.model[BBC_MODEL_ELECTRON];
    strcpy(e->system_rom, "roms/OS12.ROM");
    e->expansions = ELK_EXP_PLUS3;
    for (int i = 0; i < BBC_MACHINE_SLOT_COUNT; i++)
    {
        e->slot[i].kind = BBC_SLOT_EMPTY;
    }

    /* On with no ROM chosen: slot 13 holds the boot set's. */
    m = acorn_machine_create(ACORN_ELECTRON);
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0 && notes.notes == 0);
    CHECK(slot_is_adfs(m, 13) && !slot_is_adfs(m, 12));
    acorn_machine_destroy(m);

    /* Off: nothing is fitted. */
    e->expansions = 0;
    m = acorn_machine_create(ACORN_ELECTRON);
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0 && notes.notes == 0);
    CHECK(!slot_is_adfs(m, 13));
    acorn_machine_destroy(m);

    /* An ADFS the user chose stays, and nothing is added. */
    e->expansions = ELK_EXP_PLUS3;
    e->slot[7].kind = BBC_SLOT_ROM;
    strcpy(e->slot[7].path, "roms/adfs130.rom");
    m = acorn_machine_create(ACORN_ELECTRON);
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0 && notes.notes == 0);
    CHECK(!slot_is_adfs(m, 13) && slot_is_adfs(m, 7));
    acorn_machine_destroy(m);
    e->slot[7].kind = BBC_SLOT_EMPTY;

    /* Slot 13 taken by another ROM: the next free bank below it. */
    e->slot[13].kind = BBC_SLOT_ROM;
    strcpy(e->slot[13].path, "roms/BASIC2.ROM");
    m = acorn_machine_create(ACORN_ELECTRON);
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0 && notes.notes == 0);
    CHECK(slot_is_adfs(m, 12));
    acorn_machine_destroy(m);
    e->slot[13].kind = BBC_SLOT_EMPTY;

    /* Not on the card: a problem naming the file wanted. */
    {
        bbc_config_io_t none = io;

        none.read = no_adfs_read;
        m = acorn_machine_create(ACORN_ELECTRON);
        CHECK(bbc_config_build_acorn(&c, m, &none) == 0 && notes.notes == 1);
        CHECK(strstr(notes.last, "no ADFS ROM") != NULL &&
              strstr(notes.last, "ELKADFS.ROM") != NULL);
        acorn_machine_destroy(m);
    }
}

static int bank0_is_dfs(acorn_machine_t *m)
{
    uint8_t b[2] = {0, 0};

    return acorn_machine_peek(m, ACORN_SPACE_ROM, 0, 100, b, 2) == 0 &&
           b[0] == 0x3D && b[1] == 0x3D &&
           (acorn_machine_nv_banks(m) & 1u) != 0u;
}

static uint8_t *no_dfs_read(void *context, const char *path, size_t *size)
{
    return strcmp(path, "ELKDFS.ROM") == 0 ? NULL
                                           : fake_read(context, path, size);
}

/* The DFS ROM goes in bank 0 as sideways RAM, only with the Plus 3 on. */
static void test_plus3_dfs(void)
{
    bbc_config_t c;
    notes_t notes = {0, ""};
    bbc_config_io_t io = {&notes, fake_read, fake_note, NULL, 0, 0, NULL, NULL};
    bbc_config_model_t *e;
    acorn_machine_t *m;

    bbc_config_defaults(&c);
    c.machine = BBC_MODEL_ELECTRON;
    e = &c.model[BBC_MODEL_ELECTRON];
    strcpy(e->system_rom, "roms/OS12.ROM");
    e->expansions = ELK_EXP_PLUS3;
    e->plus3_dfs = 1;
    for (int i = 0; i < BBC_MACHINE_SLOT_COUNT; i++)
    {
        e->slot[i].kind = BBC_SLOT_EMPTY;
    }

    m = acorn_machine_create(ACORN_ELECTRON);
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0 && notes.notes == 0);
    CHECK(bank0_is_dfs(m) && slot_is_adfs(m, 13));
    acorn_machine_destroy(m);

    /* Without the Plus 3 the setting is kept and nothing is fitted. */
    e->expansions = 0;
    m = acorn_machine_create(ACORN_ELECTRON);
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0 && notes.notes == 0);
    CHECK(!bank0_is_dfs(m));
    acorn_machine_destroy(m);
    e->expansions = ELK_EXP_PLUS3;

    /* Bank 0 already chosen as RAM: a problem, nothing replaced. */
    e->slot[0].kind = BBC_SLOT_RAM;
    m = acorn_machine_create(ACORN_ELECTRON);
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0 && notes.notes == 1);
    CHECK(strstr(notes.last, "bank 0") != NULL && !bank0_is_dfs(m));
    acorn_machine_destroy(m);
    e->slot[0].kind = BBC_SLOT_EMPTY;

    /* DFS failures have their own problem, not the ADFS one. */
    {
        reports_t rep;
        bbc_config_io_t rio = {&rep, fake_read, NULL, NULL, 0, 0, NULL,
                               fake_report};

        memset(&rep, 0, sizeof(rep));
        e->slot[0].kind = BBC_SLOT_RAM;
        m = acorn_machine_create(ACORN_ELECTRON);
        CHECK(bbc_config_build_acorn(&c, m, &rio) == 0 && rep.n == 1 &&
              rep.code[0] == (int)BBC_PROB_PLUS3_NO_DFS);
        acorn_machine_destroy(m);
        e->slot[0].kind = BBC_SLOT_EMPTY;
    }

    /* Missing from the card: a problem naming the file. */
    {
        bbc_config_io_t none = io;

        none.read = no_dfs_read;
        m = acorn_machine_create(ACORN_ELECTRON);
        CHECK(bbc_config_build_acorn(&c, m, &none) == 0 && notes.notes == 2);
        CHECK(strstr(notes.last, "no DFS ROM") != NULL &&
              strstr(notes.last, "ELKDFS.ROM") != NULL);
        acorn_machine_destroy(m);
    }
}

/* The B and B+ reach the Tube through a filing system ROM that carries the
 * host code; without one the Tube is left out and the setting kept. */
static void test_modelb_tube(void)
{
    bbc_config_t c;
    notes_t notes = {0, ""};
    bbc_config_io_t io = {&notes, fake_read, fake_note, NULL, 0, 0, NULL, NULL};
    bbc_config_model_t *b;
    acorn_machine_t *m;

    bbc_config_defaults(&c);
    c.machine = BBC_MODEL_B;
    b = &c.model[BBC_MODEL_B];
    strcpy(b->system_rom, "roms/OS12.ROM");
    b->font_rom[0] = '\0';
    for (int i = 0; i < BBC_MACHINE_SLOT_COUNT; i++)
    {
        b->slot[i].kind = BBC_SLOT_EMPTY;
    }
    b->slot[15].kind = BBC_SLOT_ROM;
    strcpy(b->slot[15].path, "roms/BASIC2.ROM");
    strcpy(b->tube, "65c02");
    strcpy(b->tube_rom, "roms/Tube.rom");
    m = acorn_machine_create(ACORN_BBC);
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0);
    CHECK(notes.notes == 1 && strstr(notes.last, "Tube host code") != NULL);
    CHECK(acorn_machine_tube(m) == NULL);
    CHECK(strcmp(b->tube, "65c02") == 0);
    acorn_machine_destroy(m);

    notes.notes = 0;
    b->slot[14].kind = BBC_SLOT_ROM;
    strcpy(b->slot[14].path, "roms/dfs.rom");
    m = acorn_machine_create(ACORN_BBC);
    CHECK(bbc_config_build_acorn(&c, m, &io) == 0);
    if (access(k_dnfs, R_OK) == 0) {
        CHECK(notes.notes == 0 && acorn_machine_tube(m) != NULL);
    }
    acorn_machine_destroy(m);
}

/* Hard disc images are saved, read back and fitted on the SCSI adapter; a
 * missing one is noted. */
static void test_harddisc(void)
{
    bbc_config_t a, b;
    notes_t notes = {0, ""};
    bbc_config_io_t io = {&notes, fake_read, fake_note, NULL, 0, 0, NULL, NULL};
    bbc_config_model_t *mm;
    acorn_machine_t *m;
    char text[8192];
    uint8_t v = 0;
    int n;

    bbc_config_defaults(&a);
    a.machine = BBC_MODEL_MASTER128;
    mm = &a.model[BBC_MODEL_MASTER128];
    strcpy(mm->system_rom, "roms/BPOS2.ROM");
    mm->font_rom[0] = '\0';
    strcpy(mm->hd_image[0], "scsi/hd0.dat");
    strcpy(mm->hd_image[3], "scsi/missing.dat");
    n = bbc_config_format(&a, text, sizeof(text));
    bbc_config_defaults(&b);
    CHECK(bbc_config_parse(&b, text, (size_t)n) == 0);
    CHECK(strcmp(b.model[BBC_MODEL_MASTER128].hd_image[0], "scsi/hd0.dat") == 0);
    CHECK(strcmp(b.model[BBC_MODEL_MASTER128].hd_image[3], "scsi/missing.dat") == 0);
    CHECK(b.model[BBC_MODEL_MASTER128].hd_image[1][0] == '\0');
    CHECK(bbc_config_parse(&b, "[master128]\nbus_harddisc_image8 = x\n", 36) == 1);

    m = acorn_machine_create(ACORN_BBC);
    CHECK(bbc_config_build_acorn(&a, m, &io) == 0);
    CHECK(notes.notes == 1 && strstr(notes.last, "missing.dat") != NULL);
    /* The adapter answers with REQ high; with nothing fitted the bus floats. */
    CHECK(acorn_machine_peek(m, ACORN_SPACE_IO, 0, 0xFC41, &v, 1) == 0 && v == 0x20);
    acorn_machine_destroy(m);

    mm->hd_image[0][0] = '\0';
    m = acorn_machine_create(ACORN_BBC);
    CHECK(bbc_config_build_acorn(&a, m, &io) == 0);
    CHECK(acorn_machine_peek(m, ACORN_SPACE_IO, 0, 0xFC41, &v, 1) == 0 && v != 0x20);
    acorn_machine_destroy(m);
}

static void test_expansion_clashes(void)
{
    bbc_config_t c;
    bbc_config_model_t *e = &c.model[BBC_MODEL_ELECTRON];
    char why[80];
    int line_bad;

    bbc_config_defaults(&c);
    memset(e->fitted, 0, sizeof(e->fitted));
    e->expansions = 0u;

    /* A cartridge needs the Plus 1; the Plus 1 cannot go while one is in. */
    CHECK(bbc_config_set_model(&c, "electron", "cart1", "abr", why,
                               sizeof(why)) == -1);
    CHECK(strcmp(why, "needs the Plus 1") == 0);
    CHECK(e->cart[0].id[0] == '\0');
    CHECK(bbc_config_set_model(&c, "electron", "plus1", "on", why,
                               sizeof(why)) == 0);
    CHECK(bbc_config_set_model(&c, "electron", "cart1", "abr", why,
                               sizeof(why)) == 0);
    CHECK(bbc_config_set_model(&c, "electron", "plus1", "off", why,
                               sizeof(why)) == -1);
    CHECK(strcmp(why, "remove the Retro Hardware ABR first") == 0);
    CHECK((e->expansions & ELK_EXP_PLUS1) != 0u);
    CHECK(bbc_config_set_model(&c, "electron", "cart1", "none", why,
                               sizeof(why)) == 0);
    CHECK(bbc_config_set_model(&c, "electron", "board1", "elksd64", why,
                               sizeof(why)) == -1);
    CHECK(strcmp(why, "uses the expansion edge: remove the Plus 1") == 0);
    CHECK(e->fitted[0].id[0] == '\0');
    CHECK(bbc_config_set_model(&c, "electron", "plus1", "off", why,
                               sizeof(why)) == 0);
    CHECK(bbc_config_set_model(&c, "electron", "board1", "elksd64", why,
                               sizeof(why)) == 0);
    CHECK(bbc_config_set_model(&c, "electron", "plus1", "on", why,
                               sizeof(why)) == -1);
    CHECK(strcmp(why, "uses the expansion edge: remove the ElkSD64") ==
          0);
    CHECK(bbc_config_set_model(&c, "electron", "plus3", "on", why,
                               sizeof(why)) == 0);
    CHECK(bbc_config_set_model(&c, "electron", "firstbyte", "on", why,
                               sizeof(why)) == -1);
    CHECK(bbc_config_set_model(&c, "electron", "plus1", "on", NULL, 0u) == -1);

    /* Add-ons that need the AP5 are refused without it, and the AP5 stays
     * while one is on it. */
    bbc_config_defaults(&c);
    CHECK(bbc_config_set_model(&c, "electron", "bus_jim_ram_mb", "1", why,
                               sizeof(why)) == -1);
    CHECK(strcmp(why, "needs the AP5") == 0 && e->jim_ram_mb == 0u);
    CHECK(bbc_config_set_model(&c, "electron", "bus_music5000", "on", why,
                               sizeof(why)) == -1 && e->music5000 == 0);
    CHECK(bbc_config_set_model(&c, "electron", "bus_beebsid", "on", why,
                               sizeof(why)) == -1 && e->beebsid == 0);
    CHECK(bbc_config_set_model(&c, "electron", "tube", "65c02", why,
                               sizeof(why)) == -1 && e->tube[0] == '\0');
    CHECK(bbc_config_set_model(&c, "electron", "bus_harddisc_image0", "a.hdd",
                               why, sizeof(why)) == -1 &&
          e->hd_image[0][0] == '\0');
    /* The AP5 plugs into a cartridge slot, which the Plus 1 provides. */
    CHECK(bbc_config_set_model(&c, "electron", "ap5", "on", why,
                               sizeof(why)) == -1);
    CHECK(strcmp(why, "needs a cartridge slot") == 0 &&
          (e->expansions & ELK_EXP_AP5) == 0u);
    CHECK(bbc_config_set_model(&c, "electron", "plus1", "on", why,
                               sizeof(why)) == 0);
    CHECK(bbc_config_set_model(&c, "electron", "ap5", "on", why,
                               sizeof(why)) == 0);
    CHECK(bbc_config_set_model(&c, "electron", "plus1", "off", why,
                               sizeof(why)) == -1);
    CHECK(strcmp(why, "remove the AP5 first") == 0);
    CHECK(bbc_config_set_model(&c, "electron", "bus_jim_ram_mb", "1", why,
                               sizeof(why)) == 0 && e->jim_ram_mb == 1u);
    CHECK(bbc_config_set_model(&c, "electron", "ap5", "off", why,
                               sizeof(why)) == -1);
    CHECK(strcmp(why, "remove the JIM RAM first") == 0);
    CHECK((e->expansions & ELK_EXP_AP5) != 0u);
    /* The Model B needs no AP5. */
    CHECK(bbc_config_set_model(&c, "modelb", "bus_jim_ram_mb", "1", why,
                               sizeof(why)) == 0);

    /* A file is settled once it is read, whatever order its lines come in:
     * the first of a clashing pair in the table's order stays and each one
     * left out is reported with its reason. */
    bbc_config_defaults(&c);
    line_bad = bbc_config_parse(&c,
                                "[electron]\nplus1 = on\nboard1 = elksd128\n"
                                "cart1 = abr\n",
                                52);
    CHECK(line_bad == 1);
    CHECK((e->expansions & ELK_EXP_PLUS1) != 0u);
    CHECK(e->fitted[0].id[0] == '\0');
    CHECK(strcmp(e->cart[0].id, "abr") == 0);
    bbc_config_defaults(&c);
    CHECK(bbc_config_parse(&c, "[electron]\nboard1 = elksd128\n", 29) == 0);
    CHECK(strcmp(e->fitted[0].id, "elksd128") == 0);
}

static int settle(bbc_config_t *c, const char *ini, bad_log_t *l)
{
    memset(l, 0, sizeof(*l));
    bbc_config_defaults(c);
    return bbc_config_parse_ex(c, ini, strlen(ini), bad_note, l);
}

static void test_settled_file(void)
{
    bbc_config_t c;
    bbc_config_model_t *e = &c.model[BBC_MODEL_ELECTRON];
    bad_log_t l;

    /* The cartridge before the Plus 1 that holds it is kept. */
    CHECK(settle(&c, "[electron]\ncart1 = abr\nplus1 = on\n", &l) == 0);
    CHECK(strcmp(e->cart[0].id, "abr") == 0 &&
          (e->expansions & ELK_EXP_PLUS1) != 0u);
    /* The Plus 1 switched off after its cartridge takes the cartridge too. */
    CHECK(settle(&c, "[electron]\nplus1 = on\ncart1 = abr\nplus1 = off\n",
                 &l) == 1);
    CHECK(e->cart[0].id[0] == '\0' && (e->expansions & ELK_EXP_PLUS1) == 0u);
    CHECK(l.why[0] == BBC_PROB_INI_EXPANSION_CLASH &&
          strcmp(l.text[0], "Retro Hardware ABR: needs the Plus 1") == 0);
    /* An old card: the Plus 1 and an ElkSD64 together. */
    CHECK(settle(&c, "[electron]\nplus1 = on\nboard1 = elksd64\n", &l) == 1);
    CHECK((e->expansions & ELK_EXP_PLUS1) != 0u && e->fitted[0].id[0] == '\0');
    CHECK(strcmp(l.text[0],
                 "Ramtop ElkSD64: uses the expansion edge: remove the Plus 1") ==
          0);
    /* The same in the other order gives the same machine. */
    CHECK(settle(&c, "[electron]\nboard1 = elksd64\nplus1 = on\n", &l) == 1);
    CHECK((e->expansions & ELK_EXP_PLUS1) != 0u && e->fitted[0].id[0] == '\0');
    /* Add-ons without the AP5, however they are ordered. */
    CHECK(settle(&c,
                 "[electron]\nbus_jim_ram_mb = 1\ntube = 65c02\nap5 = on\n"
                 "ap5 = off\n",
                 &l) == 2);
    CHECK(e->jim_ram_mb == 0u && e->tube[0] == '\0' &&
          (e->expansions & ELK_EXP_AP5) == 0u);
    CHECK(settle(&c, "[electron]\nplus1 = on\nap5 = on\nbus_jim_ram_mb = 1\n",
                 &l) == 0 &&
          e->jim_ram_mb == 1u);
    /* The AP5 without a slot is dropped, and the add-ons on it with it. */
    CHECK(settle(&c, "[electron]\nap5 = on\nbus_jim_ram_mb = 1\n", &l) == 2);
    CHECK(strcmp(l.text[0], "AP5: needs a cartridge slot") == 0);
    CHECK((e->expansions & ELK_EXP_AP5) == 0u && e->jim_ram_mb == 0u);
    /* A file that sets nothing clashing reports nothing. */
    CHECK(settle(&c, "[electron]\nplus3 = on\nboard1 = elksd64\n", &l) == 0);
    CHECK(strcmp(e->fitted[0].id, "elksd64") == 0);
}

static void test_model_b_keys(void)
{
    bbc_config_t c;
    char why[80];

    bbc_config_defaults(&c);
    /* The Model B ignores the Electron's keys. */
    CHECK(bbc_config_set_model(&c, "modelb", "plus1", "on", why,
                               sizeof(why)) == 0);
}

static void test_firstbyte(void)
{
    bbc_config_t a;
    bbc_config_t b;
    bbc_config_model_t *e;
    char text[8192];
    int n;

    bbc_config_defaults(&a);
    e = &a.model[BBC_MODEL_ELECTRON];
    CHECK(bbc_config_parse(&a, "[electron]\nfirstbyte = on\n", 26) == 0);
    CHECK((e->expansions & ELK_EXP_FIRSTBYTE) != 0u);
    CHECK(bbc_config_expansions(e) == ELK_EXP_FIRSTBYTE);
    n = bbc_config_format(&a, text, sizeof(text));
    bbc_config_defaults(&b);
    CHECK(bbc_config_parse(&b, text, (size_t)n) == 0);
    CHECK((b.model[BBC_MODEL_ELECTRON].expansions & ELK_EXP_FIRSTBYTE) != 0u);

    e->expansions |= ELK_EXP_PLUS3;
    CHECK(bbc_config_firstbyte_blocked(e) == 1);
    CHECK((bbc_config_expansions(e) & ELK_EXP_FIRSTBYTE) == 0u);
    e->expansions &= ~ELK_EXP_PLUS3;
    CHECK(bbc_config_board_add(e, "elksd128") >= 0);
    CHECK(bbc_config_firstbyte_blocked(e) == 1);
    CHECK(bbc_config_expansions(e) == 0u);
}

static void test_joystick(void)
{
    static const char ini[] =
        "[joystick]\n"
        "joy1 = pad2\n"
        "joy2 = KEYS\n"
        "source = dpad\n"
        "deadzone = 30\n"
        "invert_y1 = on\n"
        "invert_x2 = 1\n"
        "fire1 = x\n"
        "fire2 = none\n"
        "keys = w, s, a, d, space, lshift\n"
        "padkey = x enter\n"
        "padkey = start esc\n"
        "padkey = x space\n"
        "padkey = start none\n";
    bbc_config_t a;
    bbc_config_t b;
    char text[8192];
    int n;

    bbc_config_defaults(&a);
    CHECK(a.joy.port[0] == BBC_JOY_PORT_AUTO && a.joy.map.deadzone == 15u);
    CHECK(a.joy.map.source == BBC_JOY_SRC_BOTH &&
          a.joy.map.fire1 == BBC_PAD_A && a.joy.map.fire2 == BBC_PAD_B);
    CHECK(a.joy.keys.up == 0x52 && a.joy.keys.fire == 0xE4);
    CHECK(bbc_config_parse(&a, ini, sizeof(ini) - 1u) == 0);
    CHECK(a.joy.port[0] == BBC_JOY_PORT_PAD2 &&
          a.joy.port[1] == BBC_JOY_PORT_KEYS);
    CHECK(a.joy.map.source == BBC_JOY_SRC_DPAD && a.joy.map.deadzone == 30u);
    CHECK(a.joy.map.invert_y[0] == 1 && a.joy.map.invert_x[1] == 1 &&
          a.joy.map.invert_x[0] == 0 && a.joy.map.invert_y[1] == 0);
    CHECK(a.joy.map.fire1 == BBC_PAD_X && a.joy.map.fire2 == -1);
    CHECK(a.joy.keys.up == 0x1A && a.joy.keys.down == 0x16 &&
          a.joy.keys.left == 0x04 && a.joy.keys.right == 0x07 &&
          a.joy.keys.fire == 0x2C && a.joy.keys.fire2 == 0xE1);
    CHECK(a.joy.padkeys.count == 1 && a.joy.padkeys.key[0].button == BBC_PAD_X &&
          a.joy.padkeys.key[0].usage == 0x2C);
    n = bbc_config_format(&a, text, sizeof(text));
    CHECK(n > 0);
    bbc_config_defaults(&b);
    CHECK(bbc_config_parse(&b, text, (size_t)n) == 0);
    CHECK(memcmp(&a.joy, &b.joy, sizeof(a.joy)) == 0);

    /* Bad values are counted and leave the setting alone. */
    CHECK(bbc_config_parse(&b, "[joystick]\ndeadzone = 51\n", 25) == 1);
    CHECK(b.joy.map.deadzone == 30u);
    CHECK(bbc_config_parse(&b, "[joystick]\njoy1 = pad3\nsource = x\n", 34) == 2);
    CHECK(bbc_config_parse(&b, "[joystick]\nfire1 = nope\nkeys = a,b\n", 35) == 2);
    CHECK(bbc_config_parse(&b, "[joystick]\nkeys = a,b,c,d,e,f,g\n", 31) == 1);
    CHECK(bbc_config_parse(&b, "[joystick]\nunknown = 1\n", 23) == 1);
    CHECK(bbc_config_parse(&b, "[joystick]\npadkey = q enter\n", 28) == 1);
    CHECK(bbc_config_parse(&b, "[joystick]\npadkey = a\n", 22) == 1);
    CHECK(bbc_config_parse(&b, "[joystick]\npadkey = a nokey\n", 28) == 1);
    CHECK(b.joy.padkeys.count == 1);
    CHECK(b.joy.port[0] == BBC_JOY_PORT_PAD2 && b.joy.keys.up == 0x1A);
}

static void test_ctl_config_paths(void)
{
    static const char *const keys[] = {"drive0", "drive1", "tape", "mmb",
                                       "rom_folder", "modelb.system_rom",
                                       "modelb.slot3", "master128.slot5",
                                       "modelb.bus_harddisc_image0",
                                       "master128.cart1_rom",
                                       "modelb.tube_rom", "modelb.font_rom"};
    static const char *const bad[] = {"config/acorn.ini", "Config/WPA_supplicant.conf",
                                      "config", "../x", "/etc/passwd", "a/../b"};
    bbc_config_t c;
    bbc_menu_action_t action;
    int drive;
    char why[80];

    bbc_config_defaults(&c);
    for (unsigned k = 0; k < sizeof keys / sizeof keys[0]; k++)
    {
        for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++)
        {
        CHECK(ctl_config_set(&c, keys[k], bad[i], &action, &drive, why, sizeof why) == -2);
        }
        CHECK(ctl_config_set(&c, keys[k], "discs/ok.rom", &action, &drive, why, sizeof why) == 0);
    }
    CHECK(strcmp(c.drive[0].path, "discs/ok.rom") == 0);
    CHECK(ctl_config_set(&c, "drive0", "", &action, &drive, why, sizeof why) == 0);
    CHECK(ctl_config_set(&c, "modelb.slot3", "ram", &action, &drive, why, sizeof why) == 0);
}

/* A file edited by a put can name protected paths: scrub clears them. */
static void test_config_scrub_protected(void)
{
    bbc_config_t c;

    bbc_config_defaults(&c);
    CHECK(bbc_config_scrub_protected(&c, ctl_path_protected) == 0);
    {
        static const char ini[] =
            "drive1 = Config/acorn.ini\n"
            "mmb = config/wpa_supplicant.conf\n"
            "tape = discs/a.uef\n"
            "[modelb]\nbus_harddisc_image1 = config\n"
            "[master128]\ncart2_rom = config/wpa_supplicant.conf\n"
            "slot4 = config/acorn.ini\n";

        (void)bbc_config_parse(&c, ini, sizeof ini - 1u);
    }
    CHECK(bbc_config_scrub_protected(&c, ctl_path_protected) == 5);
    CHECK(c.drive[1].path[0] == '\0' && c.mmb.path[0] == '\0');
    CHECK(strcmp(c.tape, "discs/a.uef") == 0);
    CHECK(bbc_config_scrub_protected(&c, ctl_path_protected) == 0);
}

static void test_ntp(void)
{
    bbc_config_t a, b;
    int n;

    bbc_config_defaults(&a);
    CHECK(a.net.ntp == BBC_NTP_AUTO && strcmp(a.net.ntp_server, "pool.ntp.org") == 0);
    CHECK(a.net.tz.minutes == 0 && a.net.tz.uk == 0);
    n = bbc_config_format(&a, text, sizeof(text));
    CHECK(n > 0 && strstr(text, "ntp") == NULL && strstr(text, "timezone") == NULL);

    bbc_config_defaults(&b);
    CHECK(parse_text(&b, "ntp = on\n") == 0 && b.net.ntp == BBC_NTP_ON);
    CHECK(parse_text(&b, "ntp = off\n") == 0 && b.net.ntp == BBC_NTP_OFF);
    CHECK(parse_text(&b, "ntp = sometimes\n") == 1 && b.net.ntp == BBC_NTP_OFF);

    CHECK(parse_text(&b, "ntp_server = time.example.org\n") == 0 && strcmp(b.net.ntp_server, "time.example.org") == 0);
    CHECK(parse_text(&b, "ntp_server = 10.0.2.2:12345\n") == 0 && strcmp(b.net.ntp_server, "10.0.2.2:12345") == 0);
    CHECK(parse_text(&b, "ntp_server = 10.0.2.2:0\n") == 1);
    CHECK(parse_text(&b, "ntp_server = 10.0.2.2:65536\n") == 1);
    CHECK(parse_text(&b, "ntp_server = 10.0.2.2:\n") == 1);
    CHECK(parse_text(&b, "ntp_server = :123\n") == 1);
    CHECK(parse_text(&b, "ntp_server = a..b\n") == 1);
    CHECK(parse_text(&b, "ntp_server = .a\n") == 1);
    CHECK(parse_text(&b, "ntp_server = a.\n") == 1);
    CHECK(parse_text(&b, "ntp_server = -a.b\n") == 1);
    CHECK(parse_text(&b, "ntp_server = a b\n") == 1);
    CHECK(parse_text(&b, "ntp_server = a_b.org\n") == 1);
    CHECK(parse_text(&b, "ntp_server = aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa\n") == 1);
    CHECK(strcmp(b.net.ntp_server, "10.0.2.2:12345") == 0);

    CHECK(parse_text(&b, "timezone = 330\n") == 0 && b.net.tz.minutes == 330 && b.net.tz.uk == 0);
    CHECK(parse_text(&b, "timezone = -300\n") == 0 && b.net.tz.minutes == -300);
    CHECK(parse_text(&b, "timezone = +60\n") == 0 && b.net.tz.minutes == 60);
    CHECK(parse_text(&b, "timezone = 840\n") == 0 && parse_text(&b, "timezone = -720\n") == 0);
    CHECK(parse_text(&b, "timezone = 841\n") == 1 && b.net.tz.minutes == -720);
    CHECK(parse_text(&b, "timezone = -721\n") == 1);
    CHECK(parse_text(&b, "timezone = 1h\n") == 1);
    CHECK(parse_text(&b, "timezone = -\n") == 1);
    CHECK(parse_text(&b, "timezone = 99999\n") == 1);
    CHECK(parse_text(&b, "timezone = UK\n") == 0 && b.net.tz.uk == 1);
    CHECK(parse_text(&b, "timezone = 60\n") == 0 && b.net.tz.uk == 0 && b.net.tz.minutes == 60);

    /* written back and read again */
    a.net.ntp = BBC_NTP_ON;
    strcpy(a.net.ntp_server, "ntp.example.org:1230");
    a.net.tz.minutes = -90;
    n = bbc_config_format(&a, text, sizeof(text));
    CHECK(strstr(text, "ntp = on") && strstr(text, "ntp_server = ntp.example.org:1230") &&
          strstr(text, "timezone = -90"));
    bbc_config_defaults(&b);
    CHECK(bbc_config_parse(&b, text, (size_t)n) == 0);
    CHECK(b.net.ntp == BBC_NTP_ON && strcmp(b.net.ntp_server, a.net.ntp_server) == 0 && b.net.tz.minutes == -90);
    a.net.tz.uk = 1;
    n = bbc_config_format(&a, text, sizeof(text));
    CHECK(strstr(text, "timezone = uk") != NULL);
    bbc_config_defaults(&b);
    CHECK(bbc_config_parse(&b, text, (size_t)n) == 0 && b.net.tz.uk == 1);
}

int main(void)
{
    test_ctl_config_paths();
    test_config_scrub_protected();
    test_harddisc();
    test_net();
    test_ntp();
    test_ram();
    test_fan();
    test_case();
    test_nvram_build();
    test_cart_build();
    test_master_cart_build();
    test_boards();
    test_tube();
    test_electron_tube();
    test_plus3_rom();
    test_plus3_dfs();
    test_modelb_tube();
    test_board_build();
    test_defaults();
    test_round_trip();
    test_parse();
    test_long_lines();
    test_builtin_slots();
    test_slot_rules();
    test_slot_rule_for();
    test_slot_check();
    test_drop_unfit();
    test_disc_kind();
    test_bad_lines();
    test_build();
    test_firstbyte();
    test_expansion_clashes();
    test_settled_file();
    test_model_b_keys();
    test_joystick();
    test_build_reports();
    test_carrier_slots();
    test_carrier_key();
    if (failures != 0) {
        printf("config: %d failures\n", failures);
        return 1;
    }
    printf("config: all tests passed\n");
    return 0;
}

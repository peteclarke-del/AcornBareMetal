#ifndef BASIC_TOK_H
#define BASIC_TOK_H

/* BBC BASIC program tokeniser and detokeniser (BASIC II and IV). Portable C
 * with caller-supplied buffers. A tokenised program is
 *   0D hi lo len <text> ... 0D FF
 * where len is 4 + the text length and the line number is big-endian. */

#include <stddef.h>
#include <stdint.h>

typedef enum
{
    BASIC_II, /* BBC B, B+, Electron */
    BASIC_IV  /* Master 128: adds COLOR and EDIT */
} basic_version_t;

/* Keyword flags, as in the keyword table of the language ROM. */
#define BASIC_KF_COND 0x01    /* not a keyword when a letter or digit follows */
#define BASIC_KF_MIDDLE 0x02  /* the next word is not at statement start */
#define BASIC_KF_START 0x04   /* the next word is at statement start */
#define BASIC_KF_FNPROC 0x08  /* the name that follows is not tokenised */
#define BASIC_KF_LINENO 0x10  /* line numbers follow */
#define BASIC_KF_LITERAL 0x20 /* REM and DATA: the rest of the line is text */
#define BASIC_KF_PSEUDO 0x40  /* statement form at statement start */

typedef struct
{
    const char *name;
    uint8_t token;
    uint8_t flags;
    uint8_t iv_only;
} basic_keyword_t;

/* The keywords in the order the language ROM searches them, and their count. */
extern const basic_keyword_t basic_keywords[];
extern const int basic_keyword_count;

/* Name of a token byte (0x80 and up, not the 0x8D line number marker), or NULL
 * when the version has no such token. */
const char *basic_token_name(basic_version_t version, uint8_t token);

/* Tokenise options. */
#define BASIC_TOK_ESCAPES 0x01 /* {&NN} stands for the byte NN */

enum
{
    BASIC_E_LONG = -1,      /* the line is over 251 bytes once tokenised */
    BASIC_E_HIGH = -2,      /* a byte of &80 or more outside a string or REM */
    BASIC_E_NUMBER = -3,    /* the line number is missing or above 32767 */
    BASIC_E_ORDER = -4,     /* line numbers are not increasing */
    BASIC_E_SPACE = -5,     /* the output buffer is full */
    BASIC_E_ESCAPE = -6,    /* a bad {&NN} escape */
    BASIC_E_FORMAT = -7     /* not a tokenised program */
};

const char *basic_error_text(int error);

/* Tokenise one line of text (no line number, no end of line). Returns the
 * tokenised length, or a negative error. */
int basic_tokenise_text(basic_version_t version, unsigned options,
                        const uint8_t *text, size_t length, uint8_t *out,
                        size_t cap);

typedef struct
{
    int line;     /* 1-based line of the source listing, 0 when none */
    int error;    /* BASIC_E_* */
} basic_error_t;

/* Tokenise a listing. Lines end in LF, CR LF or CR. A line holds a number and
 * text; a blank line is skipped and a number with no text is skipped. When
 * auto_step is above zero, lines without numbers are numbered auto_start,
 * auto_start + auto_step, ... Returns the program length in bytes, or -1 with
 * err filled in. */
long basic_tokenise_program(basic_version_t version, unsigned options,
                            const char *source, size_t length, int auto_start,
                            int auto_step, uint8_t *out, size_t cap,
                            basic_error_t *err);

/* Detokenise options. */
#define BASIC_DETOK_ESCAPES 0x01 /* bytes below &20 and above &7E, and a "{"
                                    before "&", come out as {&NN} */

/* Turn a tokenised program into a listing, one "<number><text>" line each,
 * the text exactly as stored. Only lines from first to last are written
 * (pass 0 and 65535 for all). The output ends in a NUL that is not counted.
 * Returns the length, or a negative error; *bad_offset then says where the
 * program stopped making sense. */
long basic_detokenise_program(basic_version_t version, unsigned options,
                              const uint8_t *program, size_t length,
                              unsigned first, unsigned last, char *out,
                              size_t cap, size_t *bad_offset);

#endif

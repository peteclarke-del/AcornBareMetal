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
#define BASIC_KF_LITERAL 0x20 /* REM and DATA: the rest is not tokenised */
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

#endif

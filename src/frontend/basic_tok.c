#include "basic_tok.h"

#define LINE_TEXT_MAX 251
#define LINE_NUMBER_MAX 32767
#define LINE_MARKER 0x8D

static int is_upper(int c)
{
    return c >= 'A' && c <= 'Z';
}

static int is_alpha(int c)
{
    return is_upper(c) || (c >= 'a' && c <= 'z') || c == '_';
}

static int is_digit(int c)
{
    return c >= '0' && c <= '9';
}

static int is_alnum(int c)
{
    return is_alpha(c) || is_digit(c);
}

static int is_hex(int c)
{
    return is_digit(c) || (c >= 'A' && c <= 'F');
}

const char *basic_error_text(int error)
{
    switch (error)
    {
    case BASIC_E_LONG:
        return "line too long";
    case BASIC_E_HIGH:
        return "byte of &80 or more outside a string";
    case BASIC_E_NUMBER:
        return "bad or missing line number";
    case BASIC_E_ORDER:
        return "line numbers not increasing";
    case BASIC_E_SPACE:
        return "program too large";
    case BASIC_E_ESCAPE:
        return "bad {&NN} escape";
    default:
        return "error";
    }
}

typedef struct
{
    uint8_t *out;
    size_t cap;
    size_t len;
    int error;
} sink_t;

static void put(sink_t *s, uint8_t b)
{
    if (s->len >= LINE_TEXT_MAX || s->len >= s->cap)
        s->error = BASIC_E_LONG;
    else
        s->out[s->len++] = b;
}

/* The three bytes after the 0x8D marker. */
static void put_line_number(sink_t *s, unsigned n)
{
    unsigned lo = n & 0xFF;
    unsigned hi = n >> 8;

    put(s, LINE_MARKER);
    put(s, (uint8_t)((((lo & 0xC0) >> 2) | ((hi & 0xC0) >> 4)) ^ 0x54));
    put(s, (uint8_t)((lo & 0x3F) | 0x40));
    put(s, (uint8_t)((hi & 0x3F) | 0x40));
}

/* Match a keyword at text[i]. The first table entry that the text spells in
 * full, or abbreviates with a dot, wins. Returns the entry and sets used to
 * the characters consumed. */
static const basic_keyword_t *match_keyword(basic_version_t version,
                                            const uint8_t *text, size_t n,
                                            size_t i, size_t *used)
{
    int k;

    for (k = 0; k < basic_keyword_count; k++)
    {
        const basic_keyword_t *kw = &basic_keywords[k];
        size_t j = 0;
        size_t end;

        if (kw->iv_only && version != BASIC_IV)
            continue;
        while (kw->name[j] && i + j < n && text[i + j] == (uint8_t)kw->name[j])
            j++;
        if (kw->name[j] == 0)
            end = i + j;
        else if (j > 0 && i + j < n && text[i + j] == '.')
            end = i + j + 1;
        else
            continue;
        if ((kw->flags & BASIC_KF_COND) && end < n && is_alnum(text[end]))
            continue;
        *used = end - i;
        return kw;
    }
    return 0;
}

static int decode_escapes(const uint8_t *text, size_t n, uint8_t *raw,
                          size_t *raw_len)
{
    size_t i = 0;
    size_t o = 0;

    while (i < n)
    {
        if (text[i] == '{' && i + 1 < n && text[i + 1] == '&')
        {
            int hi;
            int lo;

            if (i + 4 >= n || text[i + 4] != '}')
                return BASIC_E_ESCAPE;
            hi = text[i + 2];
            lo = text[i + 3];
            if (!is_hex(hi) || !is_hex(lo))
                return BASIC_E_ESCAPE;
            hi = hi <= '9' ? hi - '0' : hi - 'A' + 10;
            lo = lo <= '9' ? lo - '0' : lo - 'A' + 10;
            if (o >= 256)
                return BASIC_E_LONG;
            raw[o++] = (uint8_t)(hi * 16 + lo);
            i += 5;
        }
        else
        {
            if (o >= 256)
                return BASIC_E_LONG;
            raw[o++] = text[i++];
        }
    }
    *raw_len = o;
    return 0;
}

static int tokenise_raw(basic_version_t version, const uint8_t *t, size_t n,
                        sink_t *s, int escaped)
{
    size_t i = 0;
    int in_string = 0;
    int start = 1;
    int lineno = 0;

    while (i < n && !s->error)
    {
        int c = t[i];

        if (in_string)
        {
            put(s, (uint8_t)c);
            i++;
            if (c == '"')
                in_string = 0;
            continue;
        }
        if (c >= 0x80 && !escaped)
            return BASIC_E_HIGH;
        if (c == '"')
        {
            in_string = 1;
            start = 0;
            lineno = 0;
            put(s, (uint8_t)c);
            i++;
        }
        else if (c == ' ' || (c == ',' && lineno))
        {
            put(s, (uint8_t)c);
            i++;
        }
        else if (c == ':')
        {
            put(s, (uint8_t)c);
            i++;
            start = 1;
            lineno = 0;
        }
        else if (c == '*' && start)
        {
            while (i < n)
                put(s, t[i++]);
        }
        else if (lineno && is_digit(c))
        {
            unsigned v = 0;
            size_t j = i;

            while (j < n && is_digit(t[j]) && v <= 65535)
                v = v * 10 + (unsigned)(t[j++] - '0');
            if (v <= 65535)
            {
                put_line_number(s, v);
                i = j;
            }
            else
            {
                put(s, (uint8_t)c);
                i++;
            }
        }
        else if (c == '&')
        {
            put(s, (uint8_t)c);
            i++;
            while (i < n && is_hex(t[i]))
                put(s, t[i++]);
            start = 0;
            lineno = 0;
        }
        else if (is_upper(c))
        {
            size_t used;
            const basic_keyword_t *kw = match_keyword(version, t, n, i, &used);

            if (!kw)
            {
                while (i < n && is_alnum(t[i]))
                    put(s, t[i++]);
                start = 0;
                lineno = 0;
                continue;
            }
            put(s, (start && (kw->flags & BASIC_KF_PSEUDO))
                       ? (uint8_t)(kw->token + 0x40)
                       : kw->token);
            i += used;
            if (kw->flags & BASIC_KF_LITERAL)
            {
                int quoted = 0;

                while (i < n && (quoted || t[i] != ':' || kw->token == 0xF4))
                {
                    if (t[i] == '"')
                        quoted = !quoted;
                    put(s, t[i++]);
                }
            }
            else if (kw->flags & BASIC_KF_FNPROC)
            {
                while (i < n && is_alnum(t[i]))
                    put(s, t[i++]);
            }
            if (kw->flags & BASIC_KF_START)
                start = 1;
            else if (kw->flags & BASIC_KF_MIDDLE)
                start = 0;
            lineno = (kw->flags & BASIC_KF_LINENO) != 0;
        }
        else if (is_alpha(c))
        {
            while (i < n && is_alnum(t[i]))
                put(s, t[i++]);
            start = 0;
            lineno = 0;
        }
        else
        {
            put(s, (uint8_t)c);
            i++;
            start = 0;
            lineno = 0;
        }
    }
    return s->error;
}

int basic_tokenise_text(basic_version_t version, unsigned options,
                        const uint8_t *text, size_t length, uint8_t *out,
                        size_t cap)
{
    uint8_t raw[256];
    size_t raw_len = length;
    sink_t s;
    int rc;

    s.out = out;
    s.cap = cap;
    s.len = 0;
    s.error = 0;
    if (options & BASIC_TOK_ESCAPES)
    {
        rc = decode_escapes(text, length, raw, &raw_len);
        if (rc)
            return rc;
        text = raw;
    }
    else if (length > sizeof(raw))
        return BASIC_E_LONG;
    rc = tokenise_raw(version, text, raw_len, &s, (options & BASIC_TOK_ESCAPES) != 0);
    if (rc)
        return rc;
    return (int)s.len;
}

long basic_tokenise_program(basic_version_t version, unsigned options,
                            const char *source, size_t length, int auto_start,
                            int auto_step, uint8_t *out, size_t cap,
                            basic_error_t *err)
{
    size_t i = 0;
    size_t o = 0;
    int line_no = 0;
    int prev = -1;
    int next_auto = auto_start;
    int rc = 0;

    if (err)
    {
        err->line = 0;
        err->error = 0;
    }
    while (i < length)
    {
        size_t eol = i;
        const uint8_t *t;
        size_t n;
        int number = -1;
        size_t text_len;
        size_t k;

        while (eol < length && source[eol] != '\n' && source[eol] != '\r')
            eol++;
        line_no++;
        t = (const uint8_t *)source + i;
        n = eol - i;
        i = eol;
        if (i < length)
        {
            if (source[i] == '\r' && i + 1 < length && source[i + 1] == '\n')
                i++;
            i++;
        }
        k = 0;
        while (k < n && t[k] == ' ')
            k++;
        if (k == n)
            continue;
        if (is_digit(t[k]))
        {
            long v = 0;

            while (k < n && is_digit(t[k]))
            {
                v = v * 10 + (t[k++] - '0');
                if (v > LINE_NUMBER_MAX)
                {
                    rc = BASIC_E_NUMBER;
                    goto fail;
                }
            }
            number = (int)v;
        }
        else if (auto_step > 0)
        {
            number = next_auto;
            k = 0;
            if (number > LINE_NUMBER_MAX)
            {
                rc = BASIC_E_NUMBER;
                goto fail;
            }
        }
        else
        {
            rc = BASIC_E_NUMBER;
            goto fail;
        }
        if (k == n)
            continue; /* a number alone is not a line */
        if (number <= prev)
        {
            rc = BASIC_E_ORDER;
            goto fail;
        }
        if (o + 4 + 2 > cap)
        {
            rc = BASIC_E_SPACE;
            goto fail;
        }
        rc = basic_tokenise_text(version, options, t + k, n - k, out + o + 4,
                                 cap - o - 4 - 2);
        if (rc < 0)
        {
            if (rc == BASIC_E_LONG && cap - o - 4 - 2 < LINE_TEXT_MAX)
                rc = BASIC_E_SPACE;
            goto fail;
        }
        text_len = (size_t)rc;
        out[o] = 0x0D;
        out[o + 1] = (uint8_t)(number >> 8);
        out[o + 2] = (uint8_t)(number & 0xFF);
        out[o + 3] = (uint8_t)(text_len + 4);
        o += 4 + text_len;
        prev = number;
        next_auto = number + auto_step;
    }
    if (o + 2 > cap)
    {
        rc = BASIC_E_SPACE;
        line_no = 0;
        goto fail;
    }
    out[o++] = 0x0D;
    out[o++] = 0xFF;
    return (long)o;

fail:
    if (err)
    {
        err->line = line_no;
        err->error = rc;
    }
    return -1;
}

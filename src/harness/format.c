#include "format.h"

#include <stdint.h>

typedef struct {
    char *out;
    size_t cap;
    size_t pos;
} bbc_sink_t;

static void sink_char(bbc_sink_t *sink, char ch)
{
    if (sink->cap > 0 && sink->pos + 1u < sink->cap) {
        sink->out[sink->pos] = ch;
    }
    sink->pos++;
}

static void sink_repeat(bbc_sink_t *sink, char ch, size_t count)
{
    while (count-- > 0) {
        sink_char(sink, ch);
    }
}

static void sink_text(bbc_sink_t *sink, const char *text, size_t len)
{
    for (size_t i = 0; i < len; i++) {
        sink_char(sink, text[i]);
    }
}

static void sink_padded(bbc_sink_t *sink, const char *text, size_t len,
                        int width, int left, char pad)
{
    size_t pad_count = 0;

    if (width > 0 && (size_t)width > len) {
        pad_count = (size_t)width - len;
    }
    if (!left) {
        sink_repeat(sink, pad, pad_count);
    }
    sink_text(sink, text, len);
    if (left) {
        sink_repeat(sink, ' ', pad_count);
    }
}

static void sink_unsigned(bbc_sink_t *sink, uint64_t value, unsigned base,
                          int upper, int width, int left, char pad)
{
    char buf[32];
    size_t len = 0;

    if (value == 0) {
        buf[len++] = '0';
    } else {
        while (value > 0 && len < sizeof(buf)) {
            unsigned digit = (unsigned)(value % base);
            if (digit < 10u) {
                buf[len++] = (char)('0' + digit);
            } else {
                buf[len++] = (char)((upper ? 'A' : 'a') + (digit - 10u));
            }
            value /= base;
        }
    }
    for (size_t i = 0; i < len / 2u; i++) {
        char t = buf[i];
        buf[i] = buf[len - 1u - i];
        buf[len - 1u - i] = t;
    }
    sink_padded(sink, buf, len, width, left, pad);
}

static int is_digit(char ch)
{
    return ch >= '0' && ch <= '9';
}

int bbc_vsnprintf(char *out, size_t cap, const char *fmt, va_list ap)
{
    bbc_sink_t sink;

    sink.out = out;
    sink.cap = cap;
    sink.pos = 0;

    if (fmt == NULL) {
        if (cap > 0) {
            out[0] = '\0';
        }
        return 0;
    }

    while (*fmt != '\0') {
        const char *spec;
        int left = 0;
        int width = 0;
        char pad = ' ';
        int is_long = 0;
        int is_long_long = 0;
        int is_size = 0;
        char conv;

        if (*fmt != '%') {
            sink_char(&sink, *fmt++);
            continue;
        }
        spec = fmt++;
        if (*fmt == '%') {
            sink_char(&sink, '%');
            fmt++;
            continue;
        }
        for (;;) {
            if (*fmt == '-') {
                left = 1;
                fmt++;
            } else if (*fmt == '0') {
                pad = '0';
                fmt++;
            } else {
                break;
            }
        }
        while (is_digit(*fmt)) {
            width = width * 10 + (*fmt - '0');
            fmt++;
        }
        for (;;) {
            if (*fmt == 'l') {
                if (is_long) {
                    is_long_long = 1;
                }
                is_long = 1;
                fmt++;
            } else if (*fmt == 'z') {
                is_size = 1;
                fmt++;
            } else {
                break;
            }
        }
        conv = *fmt;
        if (conv == '\0') {
            sink_char(&sink, '%');
            sink_char(&sink, *spec);
            break;
        }
        fmt++;

        switch (conv) {
        case 's': {
            const char *text = va_arg(ap, const char *);
            size_t len;
            if (text == NULL) {
                text = "(null)";
            }
            len = 0;
            while (text[len] != '\0') {
                len++;
            }
            sink_padded(&sink, text, len, width, left, ' ');
            break;
        }
        case 'c': {
            char ch = (char)va_arg(ap, int);
            sink_padded(&sink, &ch, 1, width, left, ' ');
            break;
        }
        case 'u':
        case 'x':
        case 'X': {
            uint64_t value;
            if (is_long_long) {
                value = (uint64_t)va_arg(ap, unsigned long long);
            } else if (is_long) {
                value = (uint64_t)va_arg(ap, unsigned long);
            } else if (is_size) {
                value = (uint64_t)va_arg(ap, size_t);
            } else {
                value = (uint64_t)va_arg(ap, unsigned int);
            }
            sink_unsigned(&sink, value, conv == 'u' ? 10u : 16u,
                          conv == 'X', width, left, pad);
            break;
        }
        case 'd': {
            long long value;
            int negative = 0;
            unsigned long long mag;
            if (is_long_long) {
                value = va_arg(ap, long long);
            } else if (is_long) {
                value = (long long)va_arg(ap, long);
            } else {
                value = (long long)va_arg(ap, int);
            }
            if (value < 0) {
                negative = 1;
                mag = (unsigned long long)(-(value + 1)) + 1ull;
            } else {
                mag = (unsigned long long)value;
            }
            if (negative) {
                sink_char(&sink, '-');
                if (width > 0) {
                    width--;
                }
            }
            sink_unsigned(&sink, (uint64_t)mag, 10u, 0, width, left, pad);
            break;
        }
        default:
            sink_char(&sink, '%');
            sink_char(&sink, conv);
            break;
        }
    }

    if (cap > 0) {
        size_t end = sink.pos < cap - 1u ? sink.pos : cap - 1u;
        out[end] = '\0';
    }
    return (int)sink.pos;
}

int bbc_snprintf(char *out, size_t cap, const char *fmt, ...)
{
    va_list ap;
    int result;

    va_start(ap, fmt);
    result = bbc_vsnprintf(out, cap, fmt, ap);
    va_end(ap);
    return result;
}

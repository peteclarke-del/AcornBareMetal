#ifndef CTL_PROTO_H
#define CTL_PROTO_H

/* The control protocol: a line-oriented text protocol for inspecting and
 * driving the emulator over a network. This file is portable C with no
 * sockets. A transport feeds received bytes to ctl_proto_receive and sends
 * what ctl_proto_pending returns, the way rfb_server does. Commands act
 * through the ctl_ops_t table in ctl_ops.h. */

#include <stddef.h>
#include <stdint.h>

#include "ctl_ops.h"

#define CTL_LINE_MAX 255
#define CTL_ARGV_MAX 24
#define CTL_OUT_SIZE 16384
/* Room kept free before a line is run: every ordinary reply fits in it, so
 * a command never has to wait half way through. */
#define CTL_REPLY_RESERVE 1024
#define CTL_NONCE_HEX 32

/* Error numbers in "err N text" replies. */
enum
{
    CTL_E_UNKNOWN = 1,
    CTL_E_ARG = 2,
    CTL_E_ADDR = 3,
    CTL_E_LONG = 4,
    CTL_E_NOT_PAUSED = 5,
    CTL_E_BUSY = 6,
    CTL_E_NOT_FOUND = 7,
    CTL_E_BANK = 8,
    CTL_E_CARD = 9,
    CTL_E_REFUSED = 10,
    CTL_E_AUTH = 11,
    CTL_E_NO_MACHINE = 12,
    CTL_E_UNSUPPORTED = 13,
    CTL_E_TIMEOUT = 14
};

const char *ctl_error_text(int number);

/* Splits line in place on spaces and tabs. A double-quoted word may hold
 * spaces; inside quotes a backslash escapes the next character. Returns the
 * word count, or -1 for an unterminated quote or more than max words. */
int ctl_tokenize(char *line, char **argv, int max);

/* Case-insensitive, ASCII only. */
int ctl_streq(const char *a, const char *b);

typedef struct
{
    uint8_t buf[CTL_OUT_SIZE];
    size_t head; /* next byte to send */
    size_t tail; /* next byte to fill */
} ctl_out_t;

size_t ctl_out_space(const ctl_out_t *o);
/* Append; returns 0, or -1 with nothing written when it does not fit. */
int ctl_out_put(ctl_out_t *o, const void *data, size_t len);
int ctl_out_printf(ctl_out_t *o, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));

typedef struct ctl_proto ctl_proto_t;

typedef int (*ctl_handler_t)(ctl_proto_t *p, int argc, char **argv);

typedef struct
{
    const char *name;
    ctl_handler_t fn;
    uint8_t open; /* usable before login */
} ctl_command_t;

/* Command tables, each ended by a NULL name. */
extern const ctl_command_t ctl_machine_commands[];

struct ctl_proto
{
    const ctl_ops_t *ops;
    void *user;
    ctl_out_t out;
    char line[CTL_LINE_MAX + 1];
    size_t line_len;
    uint8_t overflow;  /* the line being read is too long; skip it */
    uint8_t authed;
    uint8_t password_required;
    uint8_t events;    /* events on */
    uint8_t closing;   /* quit seen: close once the output is sent */
    char nonce[CTL_NONCE_HEX + 1];
};

/* nonce is CTL_NONCE_HEX hex digits chosen by the transport for this
 * connection, or NULL. With password_required clear the connection starts
 * logged in. */
void ctl_proto_init(ctl_proto_t *p, const ctl_ops_t *ops, void *user,
                    int password_required, const char *nonce);

/* Consume received bytes. Returns how many were taken: fewer than len when
 * the output buffer is too full to run another line; offer the rest again
 * after ctl_proto_sent has made room. */
size_t ctl_proto_receive(ctl_proto_t *p, const uint8_t *data, size_t len);
const uint8_t *ctl_proto_pending(const ctl_proto_t *p, size_t *len);
void ctl_proto_sent(ctl_proto_t *p, size_t len);
/* True once the connection should close: quit was sent and the reply is out. */
int ctl_proto_done(const ctl_proto_t *p);

/* Argument parsing for handlers. All return 0, or -1 for text that is not
 * a number or overflows. ctl_parse_hex takes an optional &, $ or 0x prefix;
 * ctl_parse_dec takes plain digits. */
int ctl_parse_hex(const char *text, uint32_t *out);
int ctl_parse_dec(const char *text, uint32_t *out);
/* [SPACE:|@SLOT:]HEX: ram: shadow: andy: hazel: mos: io: romN: or @N: for
 * the CPU view with sideways slot N paged in (the address becomes an offset in
 * that slot's ROM when it falls in &8000-&BFFF). No prefix is the CPU view.
 * Returns 0 or CTL_E_ADDR. */
int ctl_parse_address(const char *text, acorn_space_t *space, int *bank,
                      uint32_t *addr);

/* Reply helpers for handlers. */
int ctl_reply(ctl_proto_t *p, const char *fmt, ...)
    __attribute__((format(printf, 2, 3)));
int ctl_reply_ok(ctl_proto_t *p);
int ctl_reply_err(ctl_proto_t *p, int number, const char *text);

#endif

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
#define CTL_REPLY_RESERVE 4096
#define CTL_NONCE_HEX 32
#define CTL_PATH_MAX_TEXT 200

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

/* A file transfer that spans several passes. */
enum
{
    CTL_XFER_NONE,
    CTL_XFER_GET,
    CTL_XFER_CRC,
    CTL_XFER_PUT,
    CTL_XFER_BASIC_GET,
    CTL_XFER_BASIC_PUT,
    CTL_XFER_SHOT
};

typedef struct
{
    uint8_t kind;
    uint8_t have_expect;
    uint8_t options; /* basic put: version, escapes, run */
    uint32_t crc;
    uint32_t expect;
    uint64_t remaining;
    uint64_t offset;
    uint64_t total;
    char path[CTL_PATH_MAX_TEXT + 1];
} ctl_xfer_t;

#define CTL_MAX_CLIENTS 4
#define CTL_OWED_MAX 4
#define CTL_OWED_LINE 144

/* The connections of one server, so a stop or a resume reaches every client
 * that asked for events and every client waiting for a stop. */
typedef struct
{
    ctl_proto_t *client[CTL_MAX_CLIENTS];
} ctl_hub_t;

typedef int (*ctl_handler_t)(ctl_proto_t *p, int argc, char **argv);

typedef struct
{
    const char *name;
    ctl_handler_t fn;
    uint8_t open; /* usable before login */
} ctl_command_t;

/* Command tables, each ended by a NULL name. */
extern const ctl_command_t ctl_machine_commands[];
extern const ctl_command_t ctl_run_commands[];
extern const ctl_command_t ctl_debug_commands[];
extern const ctl_command_t ctl_files_commands[];
extern const ctl_command_t ctl_basic_commands[];
extern const ctl_command_t ctl_media_commands[];
extern const ctl_command_t ctl_screen_commands[];

/* watch add|del|list|clear, called by the Elkulator watch command. */
int ctl_watch_extended(ctl_proto_t *p, int argc, char **argv);

/* What a parked `wait` is waiting for, besides a stop. */
#define CTL_COND_TEXT 64
typedef enum
{
    CTL_COND_NONE,
    CTL_COND_TEXT_ON_SCREEN,
    CTL_COND_PC,
    CTL_COND_FIELDS,
    CTL_COND_IDLE
} ctl_cond_t;

/* True when the parked condition of p holds. The transport polls this from
 * the control task, between fields, so the field loop pays nothing. */
int ctl_cond_met(ctl_proto_t *p);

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
    uint8_t waiting;   /* a wait command is parked */
    ctl_xfer_t xfer;
    uint8_t auth_failures; /* failed logins on this connection */
    const char *password;  /* checked by auth; not copied */
    uint32_t wait_until; /* now_ms value at which it gives up */
    uint8_t cond;        /* ctl_cond_t of the parked wait, 0 for a plain wait */
    uint32_t cond_arg;   /* the address, or the field count to reach */
    char cond_text[CTL_COND_TEXT + 1];
    ctl_hub_t *hub;
    char nonce[CTL_NONCE_HEX + 1];
    /* Wait replies and events that could not be written yet: the output was
     * full, or a transfer was running and the lines would split its data. */
    char owed[CTL_OWED_MAX][CTL_OWED_LINE];
    uint8_t owed_n;
};

/* nonce is CTL_NONCE_HEX hex digits chosen by the transport for this
 * connection, or NULL. With password_required clear the connection starts
 * logged in. */
void ctl_proto_init(ctl_proto_t *p, const ctl_ops_t *ops, void *user,
                    int password_required, const char *nonce);

/* The password a client must prove; the string must outlive the connection.
 * A transport reads auth_failures to feed its per-address table. */
void ctl_proto_set_password(ctl_proto_t *p, const char *password);

/* "reason=R pc=PPPP [id=N] [addr=.. wpc=.. val=..]" for a stop. */
int ctl_stop_text(const acorn_stop_t *stop, char *out, size_t cap);

/* Join a hub; ctl_hub_remove when the connection closes. Returns 0, or -1
 * when the hub is full. */
int ctl_hub_add(ctl_hub_t *hub, ctl_proto_t *p);
void ctl_hub_remove(ctl_hub_t *hub, ctl_proto_t *p);
/* How many connections are in the hub. */
int ctl_hub_count(const ctl_hub_t *hub);
/* The machine stopped: send "! stopped" to event clients and answer every
 * parked wait. */
void ctl_hub_stopped(ctl_hub_t *hub, const acorn_stop_t *stop,
                     const ctl_regs_t *regs);
/* The machine was released: send "! resumed" to event clients. */
void ctl_hub_resumed(ctl_hub_t *hub);
/* Write queued wait replies and events once the output has room and no
 * transfer is running. The transport calls this each pass, via the pump. */
void ctl_proto_flush_owed(ctl_proto_t *p);
/* Give up waits that ran out. */
void ctl_hub_poll(ctl_hub_t *hub, uint32_t now_ms);

/* Move a chunk of a running get or crc; the transport calls this each pass.
 * While one runs, ctl_proto_receive takes no new commands. */
void ctl_proto_pump(ctl_proto_t *p);
/* The connection ended: drop a half-received put. */
void ctl_files_abort(ctl_proto_t *p);
/* One slice of a screen capture, and the capture dropped with its client. */
void ctl_screen_pump(ctl_proto_t *p);
void ctl_screen_abort(ctl_proto_t *p);
/* True while a file transfer is running. */
int ctl_proto_transferring(const ctl_proto_t *p);

/* Time limits, in ms, after which the transport drops a silent peer. */
#define CTL_STALL_LOGIN_MS 5000u    /* from connect to login */
#define CTL_STALL_LINE_MS 30000u    /* from the first byte of a command line */
#define CTL_STALL_PUT_MS 60000u     /* between bytes of an incoming put */
#define CTL_SEND_TIMEOUT_US 30000000u /* a send the peer does not read */
#define CTL_PUT_MIN_BYTES 256u      /* per CTL_STALL_PUT_MS, in a transfer */
#define CTL_STALL_IDLE_MS 600000u   /* between commands, with nothing awaited */

/* True when the connection should be dropped. age_ms is the time since it
 * was accepted, line_ms since the line being read began, quiet_ms since the
 * last byte arrived. A client with events on or a wait parked is expected to
 * be silent, and a get, crc or screen capture is limited by the sender. */
int ctl_proto_stalled(const ctl_proto_t *p, uint32_t age_ms, uint32_t line_ms,
                      uint32_t quiet_ms);

/* True when a connection that has sent nothing for quiet_ms may be asked to
 * leave to make room: no transfer is running and the quiet time has reached
 * evict_seconds. */
int ctl_proto_evictable(const ctl_proto_t *p, uint32_t quiet_ms,
                        unsigned evict_seconds);

void ctl_basic_pump(ctl_proto_t *p);

/* Put the card right after an interrupted put or replace: an X.putold with no
 * X goes back to X, any other X.putold and every X.putnew is deleted. log gets
 * one line per file restored. */
typedef void (*ctl_recover_log_t)(const char *line);
void ctl_recover_old(const ctl_card_ops_t *card, void *user, ctl_recover_log_t log);

/* The file operations a swap needs. Both return 0 on success, no_file when
 * the name does not exist, or another status that ctl_swap_in returns. */
typedef struct
{
    int (*unlink)(void *user, const char *path);
    int (*rename)(void *user, const char *from, const char *to);
    int no_file;
} ctl_swap_ops_t;

/* Puts temp in place of final without a moment when neither exists: the old
 * file is renamed to final.putold, temp is renamed over it, then the old file
 * goes. A failed second step puts the old file back. Boot recovery
 * (ctl_recover_old) finishes the job after a power cut. Returns 0 or the
 * status of the step that failed. */
int ctl_swap_in(const ctl_swap_ops_t *ops, void *user, const char *temp,
                const char *final);
size_t ctl_basic_put_data(ctl_proto_t *p, const uint8_t *data, size_t len);
void ctl_basic_abort(ctl_proto_t *p);
/* Free the listing and program buffers unless a connection holds them. */
void ctl_basic_free(void);

uint32_t ctl_crc32_update(uint32_t crc, const void *data, size_t len);
void ctl_files_finish_put(ctl_proto_t *p);
size_t ctl_files_put_data(ctl_proto_t *p, const uint8_t *data, size_t len);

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
/* "data N", then N raw bytes, then a newline. */
int ctl_reply_data(ctl_proto_t *p, const void *data, size_t len);
int ctl_reply_ok(ctl_proto_t *p);
int ctl_reply_err(ctl_proto_t *p, int number, const char *text);

#endif

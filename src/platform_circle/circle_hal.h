#ifndef BBC_CIRCLE_HAL_H
#define BBC_CIRCLE_HAL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#include "bbc_host.h"

/* Hooks provided by the Circle kernel shell to the C17 platform backend. */
uint64_t bbc_circle_now_ns(void);
void bbc_circle_describe(char *out, size_t cap);
void bbc_circle_write(const char *text, size_t len);
/* While on, console text goes to the serial port and a queue the live loop
 * empties into the log pane, not to the screen. Safe from any core, task
 * or interrupt: the queue is entered with interrupts masked and nothing is
 * drawn by the caller. */
void bbc_circle_console_pane(int on);
size_t bbc_circle_console_take(char *out, size_t cap);
/* The same to the serial port only: not the screen or the boot status line. */
void bbc_circle_serial_write(const char *text, size_t len);
/* With queueing on, serial text is kept and bbc_circle_serial_pump() sends
 * it without waiting on the UART; the live loop pumps every pass. Turning
 * it off sends what is left at once. A line that does not fit is lost. */
void bbc_circle_serial_queue(int on);
void bbc_circle_serial_pump(void);

/* Keeps the ARM clock at its maximum unless the SoC is too hot. It checks
 * the temperature only every 4 s, so calling it every field is cheap. */
void bbc_circle_cpu_update(void);
/* Hand the ARM clock to the caller (on) or back to the throttle (off). While
 * the caller has it, the throttle's maximum is not restored; the clock still
 * drops to the minimum above the temperature limit, and returns to the
 * requested rate 3 C below it. Returns zero when the clock cannot be set. */
int bbc_circle_cpu_eco(int on);
/* The rate to hold while the caller has the clock, in MHz, clamped to the
 * board's range. Applied at once unless the SoC is over its limit. */
void bbc_circle_cpu_set_mhz(unsigned mhz);
/* The board's maximum rate at once: for a field that came near its budget at
 * a lower rate. */
void bbc_circle_cpu_raise(void);
/* The ARM clock in MHz and the SoC temperature in degrees C, or 0 where the
 * board cannot say. Each asks the firmware, so call it rarely. */
void bbc_circle_cpu_status(unsigned *mhz, unsigned *celsius);

/* The firmware's throttle flags (under-voltage, capped, throttled), or 0
 * where it cannot say. Asks the firmware, so call it rarely. */
unsigned bbc_circle_throttled(void);
/* Free heap in KiB. */
unsigned bbc_circle_free_kb(void);

/* GPIO pins, by BCM number. A pin is claimed by the first call that names it
 * and keeps its mode. Each returns nonzero if the pin cannot be used.
 * pull: 0 none, 1 up, 2 down. */
int bbc_circle_pin_input(int pin, int pull);
/* Claims the pin as an output, driven to level (0 or 1). */
int bbc_circle_pin_output(int pin, int level);
/* The level of a pin claimed as an input, or 0 if it is not one. */
int bbc_circle_pin_read(int pin);
/* Drives a pin claimed as an output. A no-op on any other pin. */
void bbc_circle_pin_write(int pin, int level);

/* Takes a GPIO pin as the fan output with the fan running. active_high says
 * which level runs it. Returns nonzero if the pin cannot be used. */
int bbc_circle_fan_start(int pin, int active_high);
/* Runs or stops the fan. A no-op before bbc_circle_fan_start. */
void bbc_circle_fan_set(int on);
/* Stops using the serial port, for a fan on its transmit pin. Notices still
 * reach the screen and the log. */
void bbc_circle_serial_release(void);

/* Waits until now_us() reaches deadline_us, sleeping (wait for interrupt)
 * while the deadline is far off and spinning the last stretch. It may return
 * early, on any interrupt, so call it in a loop that re-checks the time.
 * Core 0 only. */
void bbc_circle_sleep_until(uint64_t deadline_us);
/* The share of window_us that sleep_until spent asleep since the last call,
 * in whole percent. */
unsigned bbc_circle_idle_percent(uint64_t window_us);
/* Nonzero when a wake timer ends the sleeps; zero when only the 100 Hz tick
 * does, so core 0 sleeps only on the longest waits. */
int bbc_circle_idle_timer(void);
/* Seconds since 1970 (UTC) from the board's clock, or 0 while nothing has set
 * it (the Pi has no battery clock). */
uint64_t bbc_circle_wall_clock(void);
/* Set the board clock, seconds since 1970 (UTC). */
void bbc_circle_set_wall_clock(uint64_t utc);
/* The share of window_us that a worker core (1 to 3) spent waiting for an
 * event since the last call for that core, in whole percent. */
unsigned bbc_circle_core_idle_percent(unsigned core, uint64_t window_us);
/* Running totals for a worker core: wakes from sleep, and passes in which a
 * worker had work. */
void bbc_circle_core_counts(unsigned core, uint64_t *wakes, uint64_t *busy_passes);
/* The rate of the sleep counter over the time since the last call, in MHz,
 * when it differs from the nominal rate by over 2%; otherwise zero. */
unsigned bbc_circle_counter_mhz(void);

/* The board the image runs on, from the firmware's revision code. */
typedef struct {
    char name[32];      /* "Raspberry Pi 4 Model B" */
    char soc[12];       /* "BCM2711" */
    unsigned revision;  /* the raw revision code */
    unsigned ram_mb;
    unsigned arm_max_mhz;
    unsigned arm_min_mhz;
    unsigned build;     /* 3, 4 or 5: the Pi family this image is built for */
    int matches_build;  /* the SoC is the one this image is built for */
    const char *network; /* the Ethernet device the remote display uses */
    const char *usb;     /* the USB host controller */
} bbc_circle_board_t;

void bbc_circle_board(bbc_circle_board_t *board);
/* The board as the display options see it: its family and the clock the
 * firmware reports. */
void bbc_circle_host(bbc_host_t *host);
/* One line: model, SoC, RAM and the ARM's top clock. */
void bbc_circle_board_summary(char *out, size_t cap);

/* The SD card. Paths are relative to the root of its first FAT volume,
 * with '/' between folders, and may use long names. */
#define BBC_CIRCLE_PATH_MAX 255u

/* Called once the SD controller is up, before any file call. */
void bbc_circle_sd_ready(int emmc_ok);
/* Mount the card. Returns 1 on success. */
int bbc_circle_sd_mount(void);
/* Close what is open and unmount the card. Nothing may touch the card
 * afterwards: the card can be powered off. */
void bbc_circle_sd_unmount(void);

/* Create or replace a file and write to it, or with append set, write more
 * to the file the last call opened. The file stays open until
 * bbc_circle_report_finish. */
int bbc_circle_write_file(const char *path, const char *text, size_t len,
                          int append);
void bbc_circle_report_finish(void);

/* Write a whole file under a new name, then put it in place of the old
 * one, so a failed write leaves the old file whole. 0 on success. */
int bbc_circle_replace_file(const char *path, const void *data, size_t len);

/* Why the last card read or write failed, as a short phrase such as "card is
 * full". Meaningful only just after a failure. */
const char *bbc_circle_card_error(void);

/* True if the file exists and is marked read-only. */
int bbc_circle_file_is_readonly(const char *path);

/* Read a whole file into a buffer from malloc(), with a NUL byte after the
 * data. */
uint8_t *bbc_circle_read_file(const char *path, size_t *size_out);

/* Circle's log so far, then a "now:" line with status, as the text of the log
 * file. out holds at least BBC_CIRCLE_LOG_MAX bytes. Returns the length, 0 if
 * out is too small. */
#define BBC_CIRCLE_LOG_MAX 0x10100u
size_t bbc_circle_log_snapshot(char *out, size_t cap, const char *status);

/* The last `lines` lines of the log that fit in cap, as a string. Returns its
 * length. */
size_t bbc_circle_log_tail(char *out, size_t cap, unsigned lines);

/* Fields run since the live loop began. */
unsigned bbc_circle_fields_run(void);
/* Add a line to the log text, after what Circle has logged so far. */
void bbc_circle_log_note(const char *line);

/* A notice of a bbc_notice_kind_t: logged unless quiet. Returns its
 * bbc_notice_level_t; only a show notice belongs on the display console. */
int bbc_circle_notice(int kind, const char *text);

/* Add a bbc_prob_code_t to the list of problems, once. detail may be NULL. */
void bbc_circle_problem(int code, const char *detail);

/* A file opened for reading and writing in place, such as a disc container
 * too big to hold in memory. Writes never change the size. */
typedef struct bbc_circle_file bbc_circle_file_t;

/* Open an existing file and report its size, or return NULL. A file opened
 * without write cannot be written. Seeks in it go by a table of its
 * fragments, so they do not walk the FAT. */
bbc_circle_file_t *bbc_circle_file_open(const char *path, uint64_t *size,
                                        int write);
/* 0 on success; a read or write past the end of the file fails. */
int bbc_circle_file_read(bbc_circle_file_t *file, uint64_t offset, void *buf,
                         size_t len);
int bbc_circle_file_write(bbc_circle_file_t *file, uint64_t offset,
                          const void *buf, size_t len);
/* Push written data out to the card. */
int bbc_circle_file_sync(bbc_circle_file_t *file);
void bbc_circle_file_close(bbc_circle_file_t *file);

/* Call fn for each visible entry of a folder ("" is the root). Returns the
 * number of entries or -1. */
typedef void (*bbc_circle_dir_fn)(void *context, const char *name,
                                  int is_dir, uint32_t size);
int bbc_circle_list_dir(const char *path, bbc_circle_dir_fn fn,
                        void *context);
/* As bbc_circle_list_dir, but a name over 63 bytes is given by its short alias. */
int bbc_circle_list_dir_alias(const char *path, bbc_circle_dir_fn fn,
                              void *context);
/* 0 if the folder exists afterwards. */
int bbc_circle_make_dir(const char *path);
int bbc_circle_delete_file(const char *path);

/* Size and kind of a file or folder; 0 on success. */
int bbc_circle_stat(const char *path, uint64_t *size, int *is_dir);
int bbc_circle_rename(const char *from, const char *to);
/* Free bytes on the card; 0 on success. */
int bbc_circle_free_space(uint64_t *bytes);
/* Read len bytes at offset of a file; the bytes read, or -1. */
int bbc_circle_read_at(const char *path, uint64_t offset, void *buf,
                       size_t len);
/* One streaming writer: bbc_circle_wopen starts a new file (replacing it
 * only at bbc_circle_wclose with commit set), bbc_circle_wwrite appends.
 * Each call touches the card once. 0 on success, else a BBC_CIRCLE_W_ code. */
int bbc_circle_wopen(const char *path);
enum { BBC_CIRCLE_W_BUSY = -1, BBC_CIRCLE_W_NO_PATH = -2, BBC_CIRCLE_W_CARD = -3 };
int bbc_circle_wwrite(const void *data, size_t len);
int bbc_circle_wclose(int commit);

/* Run fn on core 3 while the live machine runs. It is called repeatedly
 * until the image finishes and returns non-zero when it found work, so that
 * core 3 sleeps once every worker is idle; bbc_circle_wake_core sends the
 * interrupt that wakes a sleeping core, and none to one that is running. -1 when the secondary cores are
 * not running. */
typedef int (*bbc_circle_worker_fn)(void);
int bbc_circle_add_worker(bbc_circle_worker_fn fn);
void bbc_circle_wake_core(unsigned core);

/* The same on any secondary core (1 to 3), with a context pointer. Up to
 * eight workers. Returns a handle, or -1. bbc_circle_remove_worker returns 0
 * once the core is no longer inside the function, so the caller may then free
 * what ctx points to, or -1 after 50 ms when it may still be: the caller must
 * then leave ctx alone, and the slot stays disabled. */
typedef int (*bbc_circle_worker_ctx_fn)(void *ctx);
int bbc_circle_add_worker_on(unsigned core, bbc_circle_worker_ctx_fn fn,
                             void *ctx);
int bbc_circle_remove_worker(int handle);
/* Non-zero when the secondary cores are running and workers can be added. */
int bbc_circle_workers_available(void);

/* Run one platform proof hook.
 * Return 1 for PASS, 0 for FAIL and -1 for NOT RUN. */
int bbc_circle_check_proof(const char *proof_id, char *detail, size_t cap);

#ifdef __cplusplus
}
#endif

#endif

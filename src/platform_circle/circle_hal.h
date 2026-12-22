#ifndef BBC_CIRCLE_HAL_H
#define BBC_CIRCLE_HAL_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Hooks provided by the Circle kernel shell to the C17 platform backend. */
uint64_t bbc_circle_now_ns(void);
void bbc_circle_describe(char *out, size_t cap);
void bbc_circle_write(const char *text, size_t len);

/* Mount the first FAT partition on the SD card. Returns 1 on success. */
int bbc_circle_sd_mount(void);

/* Write a report file on the mounted SD card. */
int bbc_circle_write_file(const char *path, const char *text, size_t len,
                          int append);

/* Read a whole file from the SD card root into a buffer from malloc(),
 * with a NUL byte after the data. Names are 8.3. */
uint8_t *bbc_circle_read_file(const char *path, size_t *size_out);
void bbc_circle_report_finish(void);

/* Run one platform proof hook.
 * Return 1 for PASS, 0 for FAIL and -1 for NOT RUN. */
int bbc_circle_check_proof(const char *proof_id, char *detail, size_t cap);

#ifdef __cplusplus
}
#endif

#endif

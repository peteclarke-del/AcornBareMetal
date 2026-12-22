#ifndef BBC_PLATFORM_H
#define BBC_PLATFORM_H

#include <stddef.h>
#include <stdint.h>

#include "bbc_harness.h"

typedef struct {
    const char *name;
    const char *kind;
    uint64_t (*now_ns)(void);
    void (*run_platform_proof)(bbc_test_context_t *ctx, const char *proof_id);
    void (*describe)(char *out, size_t cap);
    void (*write)(const char *text, size_t len);
    /* Write text to a report file. append != 0 appends to an existing file. */
    int (*write_file)(const char *path, const char *text, size_t len,
                      int append);
} bbc_platform_t;

/* Each linked platform backend provides this function. */
const bbc_platform_t *bbc_platform_current(void);

/* Read a whole file into a buffer from malloc(), with a NUL byte after the
 * data. Returns NULL if the file cannot be read; the caller frees it. */
uint8_t *bbc_platform_read_file(const char *path, size_t *size_out);

/* Shared runner entry point used by the host main() and the Pi kernel. */
int bbc_runner_main(int argc, char **argv);

#endif

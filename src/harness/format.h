#ifndef BBC_FORMAT_H
#define BBC_FORMAT_H

#include <stdarg.h>
#include <stddef.h>

/* Small freestanding formatter for the C17 runner and harness.
 * Supports %s, %c, %u, %d, %x, %X and %%, with '-', '0', width and
 * l/ll/z length modifiers. It does not support floating point. */
#ifdef __cplusplus
extern "C" {
#endif
int bbc_vsnprintf(char *out, size_t cap, const char *fmt, va_list ap);
int bbc_snprintf(char *out, size_t cap, const char *fmt, ...);
#ifdef __cplusplus
}
#endif

#endif

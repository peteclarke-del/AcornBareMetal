#ifndef BUS_JIM_H
#define BUS_JIM_H

#include <stddef.h>

#include "bus1m.h"

/* JIM RAM: up to 16 MB of RAM behind the &FD00 window, paged by &FCFE and
 * &FCFF. Each megabyte is 4096 pages. */

#define BUS_JIM_MAX_MB 16

typedef struct bus_jim bus_jim_t;

/* Returns NULL for a size outside 1 to BUS_JIM_MAX_MB or when the memory
 * cannot be had. */
bus_jim_t *bus_jim_create(unsigned mb);
void bus_jim_destroy(bus_jim_t *j);

unsigned bus_jim_size_mb(const bus_jim_t *j);

/* The registry entry for the device; it points at j, and destroying the
 * registry destroys j. */
void bus_jim_device(bus_jim_t *j, bus1m_device_t *out);

/* The platform provides the allocator for memory this large (the host
 * allocates normally; the Pi takes it from the top of its heap). The
 * defaults use calloc and free. */
void *bbc_platform_alloc_big(size_t size);
void bbc_platform_free_big(void *p);

#endif

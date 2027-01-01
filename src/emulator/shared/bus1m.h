#ifndef BUS1M_H
#define BUS1M_H

#include <stddef.h>
#include <stdint.h>

/* The 1 MHz bus: FRED at &FC00 to &FCFF and JIM at &FD00 to &FDFF. Devices
 * register the FRED addresses they answer and, for JIM, the pages. The JIM
 * page is held in &FCFE (high) and &FCFF (low); &FCFD is the device select
 * and is stored for the devices to read. */

#define BUS1M_WIDE 0
#define BUS1M_AP5_NARROW 1

#define BUS1M_MAX_DEVICES 8

/* The address a device sees for a JIM access: this bit, the page and the
 * offset in the window. */
#define BUS1M_JIM 0x1000000u

typedef struct bus1m_device
{
    const char *id;
    unsigned fred_lo, fred_hi;   /* &FC00 to &FCFF, inclusive; 0, 0 for none */
    int jim;                     /* answers the JIM pages below */
    unsigned jim_lo, jim_hi;     /* pages, inclusive */
    /* Answers its pages even where another device's range covers them, as
     * the Music 5000 does over JIM RAM. */
    int jim_shadow;
    /* effects is 0 for a debugger peek. */
    uint8_t (*read)(void *ctx, unsigned addr, uint64_t now, int effects);
    void (*write)(void *ctx, unsigned addr, uint8_t value, uint64_t now);
    void (*run)(void *ctx, uint64_t now);
    int (*irq)(void *ctx, uint64_t now);
    /* The cycle by which run or irq next needs calling, given they have been
     * called at 'now'; UINT64_MAX when neither can change before the next
     * access to the device. NULL means every cycle, for a device with run or
     * irq. A device with neither is never called. */
    uint64_t (*due)(void *ctx, uint64_t now);
    void (*reset)(void *ctx, int cold);
    /* Host side, before audio: fix the output window and take what the device
     * needs from state the host changes. After it, audio touches nothing the
     * host does and may run on another core. May be NULL; audio then does
     * both. */
    void (*audio_post)(void *ctx, unsigned frames);
    /* Add the device's sound for the field just run to 'lr', interleaved left
     * and right 16-bit-range samples at 48 kHz; may be NULL. */
    void (*audio)(void *ctx, int32_t *lr, unsigned frames);
    void (*destroy)(void *ctx);  /* called by bus1m_destroy; may be NULL */
    void *ctx;
} bus1m_device_t;

typedef struct bus1m bus1m_t;

#define BUS1M_AUDIO_CHUNK 2048

bus1m_t *bus1m_create(unsigned window_kind);
void bus1m_destroy(bus1m_t *b);

/* Returns the device's index, or -1 when it overlaps one already added (JIM
 * ranges may overlap when one device is a shadow) or lies outside the
 * window. */
int bus1m_add(bus1m_t *b, const bus1m_device_t *dev);
int bus1m_count(const bus1m_t *b);

/* Returns 1 when a device or a paging register answered. */
int bus1m_read(bus1m_t *b, uint16_t addr, uint64_t now, int effects,
               uint8_t *value);
int bus1m_write(bus1m_t *b, uint16_t addr, uint8_t value, uint64_t now);

void bus1m_run(bus1m_t *b, uint64_t now);
int bus1m_irq(bus1m_t *b, uint64_t now);
/* The first cycle after 'now' at which bus1m_run or bus1m_irq has anything to
 * do; UINT64_MAX when no device ever does until it is accessed. */
uint64_t bus1m_due(const bus1m_t *b, uint64_t now);
void bus1m_reset(bus1m_t *b, int cold);

/* Whether any device makes sound, and the sum of what they made. */
int bus1m_has_audio(const bus1m_t *b);
void bus1m_audio(bus1m_t *b, int32_t *lr, unsigned frames);

/* Mix 'n' mono frames with the devices' sound into interleaved 16-bit stereo
 * 'lr' (room for 'cap' samples); returns the frames written. Synchronous, the
 * result is this chunk's. After bus1m_audio_async the devices render on
 * another core: the result is the previous chunk's (silence the first time),
 * and the worker calls bus1m_audio_step until it returns 0. 'wake' is called
 * when a chunk is ready. A chunk the worker has not started is rendered by the
 * caller; reset and destroy finish any chunk in flight. */
size_t bus1m_audio_mix(bus1m_t *b, const int16_t *mono, size_t n, int16_t *lr,
                       size_t cap);
void bus1m_audio_async(bus1m_t *b, void (*wake)(void *), void *ctx);
void bus1m_audio_sync(bus1m_t *b);
int bus1m_audio_step(bus1m_t *b);

unsigned bus1m_jim_page(const bus1m_t *b);
unsigned bus1m_device_select(const bus1m_t *b);

#endif

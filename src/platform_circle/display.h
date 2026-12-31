#ifndef BBC_CIRCLE_DISPLAY_H
#define BBC_CIRCLE_DISPLAY_H

/* The HDMI output as two pages. The live loop draws a field into the page
 * that is not being scanned, asks for the swap, and waits for the vertical
 * sync that takes it, so what the display shows changes only in blanking.
 *
 * Where the firmware will not give a second page the output stays one page
 * and swap() does nothing: drawing is then as it was before pages. */

#include <stdint.h>

#include <circle/bcmframebuffer.h>

class bbc_display {
public:
    /* Replace the screen's buffer by one with two pages the same size.
     * Returns true when that worked; false leaves single as the only page. */
    bool open(CBcmFrameBuffer *single);

    /* The buffer whose width, height, pitch and depth describe each page. */
    CBcmFrameBuffer *fb() const { return m_fb; }
    bool paged() const { return m_paged; }

    /* The page being drawn into, and the one on show. */
    unsigned back_index() const { return m_back; }
    uint8_t *back() const { return page(m_back); }
    const uint8_t *front() const { return page(1u - m_back); }

    /* Ask for the back page to be shown at the next vertical sync, then wait
     * for that sync. When it returns the back page is the one on show and
     * the old front page is free to draw into. Returns false when the sync
     * wait failed, so the caller paces by its timer. */
    bool swap();

    /* The two halves of swap() for a caller that has other work to do while
     * the sync comes: request() asks for the back page to be shown at the
     * next sync and returns at once; settle() makes sure that sync has
     * passed and the old front page is free. A page must not be drawn into
     * between the two. period_us is the time between syncs: a settle that
     * comes that long after the request needs no wait. settle(0) never
     * waits: the caller has timed the sync itself. */
    bool request();
    bool settle(unsigned period_us);
    bool pending() const { return m_pending; }

    /* Wait for the next vertical sync without swapping. */
    bool wait_sync();

    /* Counters for the health report. */
    unsigned long swaps() const { return m_swaps; }
    unsigned max_latency_us() const { return m_max_latency_us; }
    bool sync_ok() const { return m_sync_ok; }
    uint64_t last_sync_us() const { return m_last_sync_us; }

private:
    uint8_t *page(unsigned index) const;

    CBcmFrameBuffer *m_fb = nullptr;
    bool m_paged = false;
    bool m_sync_ok = false;
    bool m_pending = false;
    uint64_t m_asked_us = 0;
    unsigned m_back = 0;
    unsigned m_pitch = 0;
    unsigned m_height = 0;
    uint8_t *m_base = nullptr;
    unsigned long m_swaps = 0;
    unsigned m_max_latency_us = 0;
    uint64_t m_last_sync_us = 0;
};

#endif

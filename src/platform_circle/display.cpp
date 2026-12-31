#include "display.h"

#include "circle_hal.h"

#include <string.h>

static uint64_t now_us(void)
{
    return bbc_circle_now_ns() / 1000u;
}

uint8_t *bbc_display::page(unsigned index) const
{
    return m_base + (size_t)index * m_pitch * m_height;
}

bool bbc_display::open(CBcmFrameBuffer *single)
{
    m_fb = single;
    m_paged = false;
    m_back = 0;
    if (single == nullptr) {
        /* Headless: no page to draw on. */
        m_height = 0;
        m_pitch = 0;
        m_base = nullptr;
        return false;
    }

    unsigned width = single->GetWidth();
    unsigned height = single->GetHeight();
    unsigned depth = single->GetDepth();

    m_height = height;
    m_pitch = single->GetPitch();
    m_base = (uint8_t *)(uintptr_t)single->GetBuffer();

    CBcmFrameBuffer *two =
        new CBcmFrameBuffer(width, height, depth, 0, 0, 0, TRUE);

    if (two == nullptr) {
        return false;
    }
    if (!two->Initialize() || two->GetVirtHeight() < 2u * height ||
        two->GetWidth() != width || two->GetHeight() != height ||
        two->GetDepth() != depth) {
        /* The firmware may have moved the buffer: the single page is
         * re-read after a failed attempt. */
        delete two;
        if (single->Initialize()) {
            m_pitch = single->GetPitch();
            m_base = (uint8_t *)(uintptr_t)single->GetBuffer();
        }
        return false;
    }
    if (!two->SetVirtualOffset(0, 0)) {
        delete two;
        if (single->Initialize()) {
            m_pitch = single->GetPitch();
            m_base = (uint8_t *)(uintptr_t)single->GetBuffer();
        }
        return false;
    }
    m_fb = two;
    m_pitch = two->GetPitch();
    m_base = (uint8_t *)(uintptr_t)two->GetBuffer();
    memset(m_base, 0, (size_t)m_pitch * m_height * 2u);
    m_paged = true;
    /* Page 0 is on show; draw into page 1. */
    m_back = 1;
    return true;
}

bool bbc_display::wait_sync()
{
    uint64_t t;

    if (!m_paged || !m_fb->WaitForVerticalSync()) {
        m_sync_ok = false;
        return false;
    }
    t = now_us();
    m_sync_ok = true;
    m_last_sync_us = t;
    return true;
}

bool bbc_display::request()
{
    if (!m_paged || m_pending) {
        return false;
    }
    m_asked_us = now_us();
    if (!m_fb->SetVirtualOffset(0, m_back * m_height)) {
        return false;
    }
    m_pending = true;
    return true;
}

bool bbc_display::settle(unsigned period_us)
{
    bool ok = true;

    if (!m_pending) {
        return true;
    }
    if (now_us() - m_asked_us < period_us) {
        ok = wait_sync();
        if (ok && m_last_sync_us - m_asked_us > m_max_latency_us) {
            m_max_latency_us = (unsigned)(m_last_sync_us - m_asked_us);
        }
    }
    m_pending = false;
    m_back = 1u - m_back;
    m_swaps++;
    return ok;
}

bool bbc_display::swap()
{
    return request() && settle(~0u);
}

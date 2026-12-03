#ifndef ANDROID_COMPATIBILITY_LAYER_PREVIEW_VIDEO_BITMAP_METRICS_H
#define ANDROID_COMPATIBILITY_LAYER_PREVIEW_VIDEO_BITMAP_METRICS_H

#include <stdint.h>

enum class VideoBitmapPath { Other, Cpu, Gpu };

struct VideoBitmapSample {
    VideoBitmapPath path = VideoBitmapPath::Other;
    uint64_t total = 0, prep = 0, setup = 0, draw = 0, end = 0, fence = 0, cleanup = 0;
};

struct VideoBitmapReport {
    uint64_t interval_ms = 0, frames = 0, gpu = 0, cpu = 0, other = 0, slow = 0;
    uint64_t total_us = 0, max_us = 0, prep_us = 0, setup_us = 0, draw_us = 0;
    uint64_t end_us = 0, fence_us = 0, cleanup_us = 0;
};

class VideoBitmapMetrics {
public:
    bool record(uint64_t now, const VideoBitmapSample &sample, VideoBitmapReport *out)
    {
        ++m_report.frames;
        if (sample.path == VideoBitmapPath::Gpu) ++m_report.gpu;
        else if (sample.path == VideoBitmapPath::Cpu) ++m_report.cpu;
        else ++m_report.other;
        if (sample.total > 10000000) ++m_report.slow;
        const uint64_t total = sample.total / 1000;
        m_report.total_us += total;
        if (total > m_report.max_us) m_report.max_us = total;
        m_report.prep_us += sample.prep / 1000;
        m_report.setup_us += sample.setup / 1000;
        m_report.draw_us += sample.draw / 1000;
        m_report.end_us += sample.end / 1000;
        m_report.fence_us += sample.fence / 1000;
        m_report.cleanup_us += sample.cleanup / 1000;
        if (m_reported && now >= m_since && now - m_since < 3000000000ull)
            return false;
        m_report.interval_ms = m_reported && now >= m_since ? (now - m_since) / 1000000 : 0;
        *out = m_report;
        m_report = {};
        m_since = now;
        m_reported = true;
        return true;
    }

private:
    bool m_reported = false;
    uint64_t m_since = 0;
    VideoBitmapReport m_report;
};

#endif

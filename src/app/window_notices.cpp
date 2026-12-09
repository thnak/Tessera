// SPDX-License-Identifier: MIT

#include "window_notices.hpp"

#include <utility>

namespace tessera::app::detail {

void WindowNotices::seed(const hal::WindowMetrics& metrics) {
    width_ = metrics.logical_width;
    height_ = metrics.logical_height;
    dpi_scale_ = metrics.dpi_scale;
}

// A focus or display event also re-applies the metrics, so a snapshot that moved nothing posts
// nothing; a window that started with no area only seeds its baseline.
void WindowNotices::note_metrics(const hal::WindowMetrics& metrics) {
    if (metrics.logical_width == width_ && metrics.logical_height == height_ &&
        metrics.dpi_scale == dpi_scale_) {
        return;
    }
    const bool seeded = width_ != 0 || height_ != 0;
    seed(metrics);
    if (seeded) {
        post(WindowNotice::Resize);
    }
}

void WindowNotices::flush() {
    if (pending_ == 0) {
        return;
    }
    const std::uint32_t pending = std::exchange(pending_, 0);
    if (hook_ == nullptr) {
        return;
    }
    for (const WindowNotice notice :
         {WindowNotice::Resize, WindowNotice::Focus, WindowNotice::Blur}) {
        if ((pending & (1U << static_cast<std::uint32_t>(notice))) != 0) {
            hook_(user_, notice);
        }
    }
}

} // namespace tessera::app::detail

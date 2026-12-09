// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/app/window_notice.hpp"
#include "tessera/hal/window.hpp"

#include <cstdint>

namespace tessera::app::detail {

// The window notices of `useWindowEvent` (#1527): a resize, focus or blur is posted by the event
// and metrics folds and delivered once per kind per driver iteration, so a burst of resizes is one
// `resize` and a handler never runs inside the platform callback.
class WindowNotices {
public:
    void set_hook(WindowNoticeHook hook, void* user) {
        hook_ = hook;
        user_ = user;
        pending_ = 0;
    }
    void post(WindowNotice notice) {
        pending_ |= 1U << static_cast<std::uint32_t>(notice);
    }
    // The size the window started at is not a resize; later a changed client size or scale is.
    void seed(const hal::WindowMetrics& metrics);
    void note_metrics(const hal::WindowMetrics& metrics);
    // Delivers what is pending to the hook, in kind order, and clears it.
    void flush();

private:
    WindowNoticeHook hook_ = nullptr;
    void* user_ = nullptr;
    std::uint32_t pending_ = 0;
    std::uint32_t width_ = 0;
    std::uint32_t height_ = 0;
    float dpi_scale_ = 0.0f;
};

} // namespace tessera::app::detail

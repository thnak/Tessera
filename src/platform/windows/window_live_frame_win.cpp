// SPDX-License-Identifier: MIT

#include "window_live_frame_win.hpp"

namespace tessera::hal::detail {
namespace {

constexpr UINT_PTR kLiveFrameTimer = 0x7E55;
constexpr UINT kLiveFrameTimerMs = 16;

} // namespace

void win32_live_frame_timer(HWND window, bool start) {
    if (window == nullptr) {
        return;
    }
    if (start) {
        SetTimer(window, kLiveFrameTimer, kLiveFrameTimerMs, nullptr);
    } else {
        KillTimer(window, kLiveFrameTimer);
    }
}

bool win32_is_live_frame_timer(WPARAM timer_id) noexcept {
    return timer_id == kLiveFrameTimer;
}

} // namespace tessera::hal::detail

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

LRESULT win32_def_proc_live(HWND window, UINT message, WPARAM wparam, LPARAM lparam,
                            bool& in_size_move) {
    const bool modal_press = message == WM_NCLBUTTONDOWN &&
                             (wparam == HTCAPTION || (wparam >= HTLEFT && wparam <= HTBOTTOMRIGHT));
    if (!modal_press || in_size_move) {
        return DefWindowProcW(window, message, wparam, lparam);
    }
    in_size_move = true;
    win32_live_frame_timer(window, true);
    const LRESULT result = DefWindowProcW(window, message, wparam, lparam);
    in_size_move = false;
    win32_live_frame_timer(window, false);
    return result;
}

} // namespace tessera::hal::detail

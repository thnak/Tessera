// SPDX-License-Identifier: MIT
//
// The timer that keeps live-resize frames flowing while the OS modal size/move loop owns the
// thread. The loop only delivers messages, so a dropped live frame (busy slot, skipped acquire) or
// an animation could not advance while the pointer holds still; WM_TIMER is delivered inside it.

#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>

namespace tessera::hal::detail {

// Starts (WM_ENTERSIZEMOVE) or stops (WM_EXITSIZEMOVE) the ~16 ms live-frame timer.
void win32_live_frame_timer(HWND window, bool start);

// True when a WM_TIMER wparam is the live-frame timer.
[[nodiscard]] bool win32_is_live_frame_timer(WPARAM timer_id) noexcept;

} // namespace tessera::hal::detail

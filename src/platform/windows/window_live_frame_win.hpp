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

// DefWindowProc for a non-client message. A press on the caption or a sizing border makes the OS
// run its own loop from the press until the button comes up, and WM_ENTERSIZEMOVE only arrives once
// the pointer has moved; without a timer from the press, a held button freezes every animation
// until the drag starts. So for such a press the timer runs, and `in_size_move` is true, for the
// duration of that loop. Any other message goes straight to DefWindowProc.
LRESULT win32_def_proc_live(HWND window, UINT message, WPARAM wparam, LPARAM lparam,
                            bool& in_size_move);

} // namespace tessera::hal::detail

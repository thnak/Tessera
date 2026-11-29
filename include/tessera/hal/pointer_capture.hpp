// SPDX-License-Identifier: MIT

#pragma once

// The pointer-capture seam (issue #1096, split from #1089; docs/design/hal.md section 10).
//
// An app asks for the pointer to be confined to its window or locked in place (drag-capture,
// camera-style relative control). The mode is app-visible intent; the platform maps it onto its
// native mechanism (Win32 ClipCursor + raw input, X11 XGrabPointer + XI2 raw motion, Wayland
// zwp_pointer_constraints_v1 + zwp_relative_pointer_v1) and reports what it resolved in
// `WindowMetrics::pointer_capture`. Nothing here names a native handle (ADR-020).

#include <cstdint>
#include <string_view>

namespace tessera::hal {

enum class PointerCaptureMode : std::uint8_t {
    // The pointer moves freely; the initial value of every window.
    None,
    // The pointer stays inside the window but still moves and reports absolute positions.
    Confine,
    // The pointer is held in place and hidden; motion is reported as relative deltas only.
    Lock,
};

[[nodiscard]] constexpr std::string_view to_string(PointerCaptureMode mode) noexcept {
    switch (mode) {
    case PointerCaptureMode::None:
        return "none";
    case PointerCaptureMode::Confine:
        return "confine";
    case PointerCaptureMode::Lock:
        return "lock";
    }
    return "none";
}

} // namespace tessera::hal

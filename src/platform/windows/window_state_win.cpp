// SPDX-License-Identifier: MIT

#include "window_state_win.hpp"

#include "window_display_win.hpp"
#include "window_fullscreen_win.hpp"

#include <algorithm>
#include <cstdint>

namespace tessera::hal::detail {

bool fill_win32_window_state(HWND window, WindowMetrics& metrics) {
    RECT client{};
    if (GetClientRect(window, &client) == FALSE) {
        return false;
    }
    const UINT dpi = win32_window_dpi(window);
    metrics.physical_width =
        static_cast<std::uint32_t>(std::max<LONG>(client.right - client.left, 0));
    metrics.physical_height =
        static_cast<std::uint32_t>(std::max<LONG>(client.bottom - client.top, 0));
    metrics.logical_width = win32_logical_from_physical(metrics.physical_width, dpi);
    metrics.logical_height = win32_logical_from_physical(metrics.physical_height, dpi);
    metrics.dpi_scale = win32_dpi_scale(dpi);
    metrics.minimized = IsIconic(window) != FALSE;
    metrics.maximized = IsZoomed(window) != FALSE;
    metrics.fullscreen = win32_is_fullscreen(window);
    // Display capabilities (docs/specs/os-events-v1.md section 4): the per-event monitor snapshot
    // (assumption flags set when the OS could not answer), not a topology query.
    fill_win32_display_capabilities(window, metrics);
    return true;
}

} // namespace tessera::hal::detail

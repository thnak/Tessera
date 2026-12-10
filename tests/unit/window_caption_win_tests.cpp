// SPDX-License-Identifier: MIT
//
// The Win32 non-client hit test of the custom title bar as a deterministic table
// (docs/specs/window-chrome-v1.md section 8.1, "Hit-test contract"): every row is a point in
// physical client pixels, the window state and the DPI, and the HT* code Windows must be told. The
// resolver is display-free (`win32_resolve_hit`), so no window or cursor is needed; the real
// window path is covered by window_win32. Also pins the maximized WM_NCCALCSIZE rectangle.

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "window_caption_win.hpp"

#include <array>
#include <iostream>
#include <span>

namespace {

using tessera::hal::CaptionRegion;
using tessera::hal::CaptionRegionKind;
using tessera::hal::WindowRect;
using tessera::hal::detail::win32_custom_client_rect;
using tessera::hal::detail::win32_resolve_hit;
using tessera::hal::detail::Win32CaptionState;

int failures = 0;

void expect(bool condition, const char* message) {
    if (!condition) {
        std::cerr << "window_caption_win: " << message << "\n";
        ++failures;
    }
}

// The regions of a 1000 logical pixel wide bar, as WindowChrome publishes them (hit order: close,
// maximise, minimise, mark, drag strip).
const std::array<CaptionRegion, 5> kRegions{
    CaptionRegion{WindowRect{954, 0, 46, 32}, CaptionRegionKind::Close},
    CaptionRegion{WindowRect{908, 0, 46, 32}, CaptionRegionKind::Maximize},
    CaptionRegion{WindowRect{862, 0, 46, 32}, CaptionRegionKind::Minimize},
    CaptionRegion{WindowRect{0, 0, 32, 32}, CaptionRegionKind::SystemMenu},
    CaptionRegion{WindowRect{32, 0, 830, 32}, CaptionRegionKind::Drag},
};

struct Row {
    const char* name;
    LONG x;
    LONG y;
    bool maximized;
    int dpi;
    LRESULT expected;
};

// 1000 x 700 logical client at 96 DPI is 1000 x 700 physical; at 144 DPI the same logical window is
// 1500 x 1050 physical and the 4 logical pixel resize border is 6 physical.
constexpr Row kRows[] = {
    {"client area below the bar", 500, 100, false, 96, HTCLIENT},
    {"drag strip", 500, 16, false, 96, HTCAPTION},
    {"left edge", 2, 100, false, 96, HTLEFT},
    {"right edge", 998, 100, false, 96, HTRIGHT},
    {"bottom edge", 500, 698, false, 96, HTBOTTOM},
    {"top edge beats the drag strip", 500, 1, false, 96, HTTOP},
    {"top-left corner", 1, 1, false, 96, HTTOPLEFT},
    {"top-right corner beats close", 998, 1, false, 96, HTTOPRIGHT},
    {"bottom-left corner", 1, 698, false, 96, HTBOTTOMLEFT},
    {"bottom-right corner", 998, 698, false, 96, HTBOTTOMRIGHT},
    {"system menu mark", 10, 16, false, 96, HTSYSMENU},
    {"minimise", 880, 16, false, 96, HTMINBUTTON},
    {"maximise answers HTMAXBUTTON (Snap Layouts)", 930, 16, false, 96, HTMAXBUTTON},
    {"close", 980, 16, false, 96, HTCLOSE},
    {"first pixel of close", 954, 16, false, 96, HTCLOSE},
    {"last pixel of maximise", 953, 16, false, 96, HTMAXBUTTON},
    {"just below the bar", 980, 32, false, 96, HTCLIENT},
    {"maximized has no left border", 2, 100, true, 96, HTCLIENT},
    {"maximized top edge is caption", 500, 1, true, 96, HTCAPTION},
    {"maximized corner reaches close", 998, 1, true, 96, HTCLOSE},
    {"144 dpi left edge (6 px border)", 5, 200, false, 144, HTLEFT},
    {"144 dpi inside the border", 7, 200, false, 144, HTCLIENT},
    {"144 dpi close (physical 1470, 24)", 1470, 24, false, 144, HTCLOSE},
    {"144 dpi drag strip", 750, 24, false, 144, HTCAPTION},
};

} // namespace

int main() {
    for (const Row& row : kRows) {
        const LONG width = 1000 * row.dpi / 96;
        const LONG height = 700 * row.dpi / 96;
        const LRESULT got =
            win32_resolve_hit(std::span<const CaptionRegion>(kRegions), POINT{row.x, row.y}, width,
                              height, row.maximized, row.dpi);
        if (got != row.expected) {
            std::cerr << "window_caption_win: " << row.name << ": expected " << row.expected
                      << ", got " << got << "\n";
            ++failures;
        }
    }

    // No published regions: only the resize border answers; the middle is client area.
    expect(win32_resolve_hit({}, POINT{500, 16}, 1000, 700, false, 96) == HTCLIENT,
           "without regions the bar position is client area");

    // The state: requested from creation, or published regions, both mean "custom".
    {
        Win32CaptionState state;
        expect(!state.custom(), "a default state is the system frame");
        state.requested = true;
        expect(state.custom(), "a requested custom bar is custom before any region exists");
        state.requested = false;
        state.count = 1;
        expect(state.custom(), "a published region makes the frame custom");
    }

    // WM_NCCALCSIZE: Windows proposes the maximized rectangle inflated by the invisible frame on
    // every side; the custom client area gives it back, and an auto-hide taskbar costs one pixel.
    {
        const RECT proposed{-8, -8, 1928, 1088};
        const RECT same = win32_custom_client_rect(proposed, false, 8, 8, false);
        expect(EqualRect(&same, &proposed) != FALSE, "a restored window keeps the whole rectangle");
        const RECT maximized = win32_custom_client_rect(proposed, true, 8, 8, false);
        expect(maximized.left == 0 && maximized.top == 0 && maximized.right == 1920 &&
                   maximized.bottom == 1080,
               "a maximized window is inset by the frame to exactly the monitor");
        const RECT autohide = win32_custom_client_rect(proposed, true, 8, 8, true);
        expect(autohide.bottom == 1079 && autohide.right == 1920,
               "an auto-hide taskbar leaves one pixel at the bottom edge");
        const RECT dpi_scaled =
            win32_custom_client_rect(RECT{-12, -12, 2892, 1632}, true, 12, 12, false);
        expect(dpi_scaled.left == 0 && dpi_scaled.right == 2880 && dpi_scaled.bottom == 1620,
               "the frame inset follows the per-monitor DPI value");
    }

    if (failures != 0) {
        std::cerr << "window_caption_win: " << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "window_caption_win: ok\n";
    return 0;
}

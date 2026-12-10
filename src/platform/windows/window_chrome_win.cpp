// SPDX-License-Identifier: MIT
//
// DWM chrome attributes (window-chrome-v1.md sections 3.3, 4 and 9). Every attribute is a single
// bounded DwmSetWindowAttribute call on the window's own thread, so applying chrome never waits for
// the compositor (C8). An attribute an older build does not know returns a failure HRESULT, which
// becomes `Partial` and one TESSERA_CHROME_UNSUPPORTED line in the app layer, never an error.

#include "window_chrome_win.hpp"

#include <dwmapi.h>

namespace tessera::hal::detail {
namespace {

// Documented attribute ids, spelled here so an older SDK still compiles.
constexpr DWORD kDwmUseImmersiveDarkMode = 20;       // DWMWA_USE_IMMERSIVE_DARK_MODE (2004+)
constexpr DWORD kDwmUseImmersiveDarkModeBefore = 19; // the same attribute before build 18985
constexpr DWORD kDwmCaptionColor = 35;               // DWMWA_CAPTION_COLOR (Windows 11 22H2)
constexpr DWORD kDwmTextColor = 36;                  // DWMWA_TEXT_COLOR (Windows 11 22H2)

COLORREF to_colorref(ChromeColor color) noexcept {
    return RGB(color.r, color.g, color.b);
}

bool set_dark_mode(HWND window, bool dark) noexcept {
    const BOOL value = dark ? TRUE : FALSE;
    return SUCCEEDED(
               DwmSetWindowAttribute(window, kDwmUseImmersiveDarkMode, &value, sizeof(value))) ||
           SUCCEEDED(DwmSetWindowAttribute(window, kDwmUseImmersiveDarkModeBefore, &value,
                                           sizeof(value)));
}

} // namespace

ChromeResult win32_apply_chrome(HWND window, const ChromeRequest& request) noexcept {
    if (window == nullptr) {
        return ChromeResult::Skipped;
    }
    bool all_applied = set_dark_mode(window, request.scheme == ChromeScheme::Dark);
    if (!request.custom_title_bar) {
        // The system title bar: tint it with the pair where the OS can. The custom bar paints its
        // own colours, so these two attributes would only tint the (invisible) frame.
        const COLORREF caption = to_colorref(request.background);
        const COLORREF text = to_colorref(request.foreground);
        const bool caption_ok =
            SUCCEEDED(DwmSetWindowAttribute(window, kDwmCaptionColor, &caption, sizeof(caption)));
        const bool text_ok =
            SUCCEEDED(DwmSetWindowAttribute(window, kDwmTextColor, &text, sizeof(text)));
        all_applied = all_applied && caption_ok && text_ok;
    }
    return all_applied ? ChromeResult::Applied : ChromeResult::Partial;
}

} // namespace tessera::hal::detail

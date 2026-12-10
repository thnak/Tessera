// SPDX-License-Identifier: MIT
//
// Win32 non-client hit testing for the opt-in custom title bar (window-chrome-v1.md section 8.1).
//
// Two rules make this a HAL concern rather than a scene one:
//
//   * The window must stay resizable. A client-side caption removes the OS frame, so the resize
//     border has to be synthesized here, and it wins over a caption region so a control parked in
//     the corner never takes away the resize handle.
//   * The answer is an HT* code, never a scene node. The framework says *where* its controls are
//     (logical pixels, region kinds); this file says *what* Windows does with a hit.
//
// Coordinates: WM_NCHITTEST reports screen pixels, the regions are logical client pixels, so every
// comparison converts through the window's DPI and client origin.

#include "window_caption_win.hpp"
#include "window_display_win.hpp"

#include <algorithm>
#include <cmath>
#include <dwmapi.h>
#include <shellapi.h>
#include <windowsx.h>

namespace tessera::hal::detail {
namespace {

float dpi_scale_of(int dpi) noexcept {
    return dpi > 0 ? static_cast<float>(dpi) / 96.0f : 1.0f;
}

// Screen point to logical client pixels: GetClientRect's origin is the client area, and
// ScreenToClient gives its position on screen.
bool to_logical_client(HWND window, POINT screen_point, float scale, float& x, float& y) noexcept {
    POINT client = screen_point;
    if (window == nullptr || ScreenToClient(window, &client) == FALSE) {
        return false;
    }
    x = static_cast<float>(client.x) / scale;
    y = static_cast<float>(client.y) / scale;
    return true;
}

int resize_border_physical(int dpi) noexcept {
    const int scaled = static_cast<int>(std::lround(kCaptionResizeBorder * dpi_scale_of(dpi)));
    return std::max(scaled, 1);
}

// The resize-border answer for a point in physical client pixels, or 0 when the point is not on the
// border. A maximized window has no border: Windows disables resizing there, and keeping the edge
// for a region is what lets a control sit flush against it.
LRESULT border_hit(bool maximized, POINT local, LONG width, LONG height, int dpi) noexcept {
    if (maximized) {
        return 0;
    }
    const int border = resize_border_physical(dpi);
    if (local.x < border) {
        return local.y < border ? HTTOPLEFT : (local.y >= height - border ? HTBOTTOMLEFT : HTLEFT);
    }
    if (local.x >= width - border) {
        return local.y < border ? HTTOPRIGHT
                                : (local.y >= height - border ? HTBOTTOMRIGHT : HTRIGHT);
    }
    if (local.y < border) {
        return HTTOP;
    }
    if (local.y >= height - border) {
        return HTBOTTOM;
    }
    return 0;
}

} // namespace

void win32_set_caption_regions(HWND window, Win32CaptionState& state,
                               std::span<const CaptionRegion> regions) noexcept {
    const bool was_custom = state.custom();
    state.regions = make_caption_regions(regions, state.count);
    // A custom caption needs the non-client area to be client area; the framework's regions then
    // provide drag and control answers. The hit test is resolved per message, so publishing regions
    // is free until the next hit; the frame change is what makes WM_NCCALCSIZE report no frame. It
    // fires on a transition only (either way): a republish per resize must not recompute it.
    if (window != nullptr && state.custom() != was_custom) {
        SetWindowPos(window, nullptr, 0, 0, 0, 0,
                     SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER);
    }
}

bool win32_install_custom_frame(HWND window, bool translucent) noexcept {
    if (window == nullptr) {
        return false;
    }
    bool shadow = true;
    if (!translucent) {
        // One pixel of extended frame is what keeps DWM's shadow (and Windows 11's rounded corners)
        // on a window whose non-client area is client area.
        const MARGINS margins{0, 0, 1, 0};
        shadow = SUCCEEDED(DwmExtendFrameIntoClientArea(window, &margins));
    }
    SetWindowPos(window, nullptr, 0, 0, 0, 0,
                 SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOOWNERZORDER |
                     SWP_NOACTIVATE);
    return shadow;
}

RECT win32_custom_client_rect(RECT proposed, bool maximized, int frame_x, int frame_y,
                              bool autohide_taskbar_bottom) noexcept {
    if (!maximized) {
        return proposed;
    }
    proposed.left += frame_x;
    proposed.right -= frame_x;
    proposed.top += frame_y;
    proposed.bottom -= frame_y;
    if (autohide_taskbar_bottom) {
        // Leave one pixel so the pointer can still reach an auto-hide taskbar at the screen edge.
        proposed.bottom -= 1;
    }
    return proposed;
}

namespace {

// The invisible resize frame Windows adds around a maximized window, which the custom caption has
// to give back (otherwise the window's edges hang off the monitor).
RECT custom_nc_calc_rect(HWND window, RECT proposed, int dpi) noexcept {
    const bool maximized = IsZoomed(window) != FALSE;
    if (!maximized) {
        return proposed;
    }
    const UINT udpi = static_cast<UINT>(dpi > 0 ? dpi : 96);
    const int padded = GetSystemMetricsForDpi(SM_CXPADDEDBORDER, udpi);
    const int frame_x = GetSystemMetricsForDpi(SM_CXFRAME, udpi) + padded;
    const int frame_y = GetSystemMetricsForDpi(SM_CYFRAME, udpi) + padded;
    bool autohide = false;
    MONITORINFO info{};
    info.cbSize = sizeof(info);
    if (GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info) != FALSE) {
        // An auto-hide taskbar takes no work-area space, so work area == monitor area.
        APPBARDATA bar{};
        bar.cbSize = sizeof(bar);
        autohide = (SHAppBarMessage(ABM_GETSTATE, &bar) & ABS_AUTOHIDE) != 0 &&
                   EqualRect(&info.rcWork, &info.rcMonitor) != FALSE;
    }
    return win32_custom_client_rect(proposed, true, frame_x, frame_y, autohide);
}

} // namespace

std::uint8_t win32_caption_hot_at(HWND window, const Win32CaptionState& state, int dpi,
                                  POINT screen_point) noexcept {
    float x = 0.0f;
    float y = 0.0f;
    if (window == nullptr || !state.custom() ||
        !to_logical_client(window, screen_point, dpi_scale_of(dpi), x, y)) {
        return 0;
    }
    const CaptionRegion* region = caption_region_at(state.view(), x, y);
    if (region == nullptr || !is_caption_button(region->kind)) {
        return 0;
    }
    return static_cast<std::uint8_t>(static_cast<std::uint8_t>(region->kind) + 1U);
}

bool win32_custom_caption_nc_calc_size(const Win32CaptionState& state, WPARAM wparam) noexcept {
    // wparam == FALSE spells "no client-area rectangle to compute" (a frame-only change), which
    // keeps the documented default handling.
    return state.custom() && wparam != FALSE;
}

bool win32_custom_caption_message(HWND window, Win32CaptionState& state, UINT message,
                                  WPARAM wparam, LPARAM lparam, int dpi, LRESULT& answer,
                                  bool& hot_changed) noexcept {
    hot_changed = false;
    if (window == nullptr || !state.custom()) {
        return false;
    }
    switch (message) {
    case WM_NCCALCSIZE: {
        if (!win32_custom_caption_nc_calc_size(state, wparam)) {
            return false;
        }
        auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lparam);
        if (params != nullptr) {
            params->rgrc[0] = custom_nc_calc_rect(window, params->rgrc[0], dpi);
        }
        answer = 0;
        return true;
    }
    case WM_NCMOUSEMOVE: {
        const POINT screen{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
        const std::uint8_t hot = win32_caption_hot_at(window, state, dpi, screen);
        if (!state.leave_tracked) {
            // Without this the button would stay hot after the pointer left the window.
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE | TME_NONCLIENT, window, 0};
            state.leave_tracked = TrackMouseEvent(&track) != FALSE;
        }
        hot_changed = hot != state.hot;
        state.hot = hot;
        return false;
    }
    case WM_NCMOUSELEAVE:
        state.leave_tracked = false;
        hot_changed = state.hot != 0;
        state.hot = 0;
        return false;
    case WM_NCHITTEST:
        answer = win32_custom_caption_hit_test(window, state, dpi);
        return true;
    case WM_NCLBUTTONDOWN:
        if (!win32_custom_caption_button_down(window, state, dpi, lparam)) {
            return false;
        }
        answer = 0;
        return true;
    default:
        return false;
    }
}

LRESULT win32_resolve_hit(std::span<const CaptionRegion> regions, POINT local, LONG width,
                          LONG height, bool maximized, int dpi) noexcept {
    if (const LRESULT border = border_hit(maximized, local, width, height, dpi); border != 0) {
        return border;
    }
    const float scale = dpi_scale_of(dpi);
    const CaptionRegion* region = caption_region_at(regions, static_cast<float>(local.x) / scale,
                                                    static_cast<float>(local.y) / scale);
    if (region == nullptr) {
        return HTCLIENT;
    }
    switch (region->kind) {
    case CaptionRegionKind::Drag:
        return HTCAPTION;
    case CaptionRegionKind::SystemMenu:
        return HTSYSMENU;
    case CaptionRegionKind::Minimize:
        return HTMINBUTTON;
    case CaptionRegionKind::Maximize:
        // The distinct code is what makes Snap Layouts fly out on Windows 11; Windows 10 treats it
        // as a caption button like any other.
        return HTMAXBUTTON;
    case CaptionRegionKind::Close:
        return HTCLOSE;
    }
    return HTCLIENT;
}

LRESULT win32_custom_caption_hit_test(HWND window, const Win32CaptionState& state,
                                      int dpi) noexcept {
    if (window == nullptr || !state.custom()) {
        return HTCLIENT;
    }
    RECT client{};
    POINT screen{};
    if (GetClientRect(window, &client) == FALSE || GetCursorPos(&screen) == FALSE) {
        return HTCLIENT;
    }
    POINT local = screen;
    if (ScreenToClient(window, &local) == FALSE) {
        return HTCLIENT;
    }
    return win32_resolve_hit(state.view(), local, client.right - client.left,
                             client.bottom - client.top, IsZoomed(window) != FALSE, dpi);
}

bool win32_custom_caption_button_down(HWND window, const Win32CaptionState& state, int dpi,
                                      LPARAM lparam) noexcept {
    if (window == nullptr || !state.custom()) {
        return false;
    }
    const POINT screen{GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam)};
    float x = 0.0f;
    float y = 0.0f;
    if (!to_logical_client(window, screen, dpi_scale_of(dpi), x, y)) {
        return false;
    }
    const CaptionRegion* region = caption_region_at(state.view(), x, y);
    if (region == nullptr || !is_caption_button(region->kind)) {
        // Drag and system-menu regions keep the OS behaviour (the modal move loop, the window
        // menu).
        return false;
    }
    win32_perform_caption_button(window, region->kind);
    return true;
}

bool win32_caption_button_at(HWND window, const Win32CaptionState& state, int dpi,
                             POINT screen_point) noexcept {
    float x = 0.0f;
    float y = 0.0f;
    if (window == nullptr || !state.custom() ||
        !to_logical_client(window, screen_point, dpi_scale_of(dpi), x, y)) {
        return false;
    }
    const CaptionRegion* region = caption_region_at(state.view(), x, y);
    return region != nullptr && is_caption_button(region->kind);
}

void win32_perform_caption_button(HWND window, CaptionRegionKind kind) noexcept {
    if (window == nullptr) {
        return;
    }
    switch (kind) {
    case CaptionRegionKind::Minimize:
        ShowWindow(window, SW_MINIMIZE);
        return;
    case CaptionRegionKind::Maximize:
        ShowWindow(window, IsZoomed(window) != FALSE ? SW_RESTORE : SW_MAXIMIZE);
        return;
    case CaptionRegionKind::Close:
        // The same WM_CLOSE the OS posts for its own close button, so graceful shutdown stays one
        // path (window.cpp turns it into the normalized Close event).
        PostMessageW(window, WM_CLOSE, 0, 0);
        return;
    case CaptionRegionKind::Drag:
    case CaptionRegionKind::SystemMenu:
        return;
    }
}

void win32_set_title(HWND window, DWORD owner_thread, std::string_view title) {
    if (window == nullptr || GetCurrentThreadId() != owner_thread) {
        return;
    }
    const std::wstring wide = win32_widen(title);
    SetWindowTextW(window, wide.c_str());
}

} // namespace tessera::hal::detail

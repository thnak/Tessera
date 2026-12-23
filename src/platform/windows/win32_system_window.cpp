// SPDX-License-Identifier: MIT

#include "system_event_mapping.hpp"
#include "win32_system_window.hpp"
#include "window_display_win.hpp"

#include <cwchar>

namespace tessera::hal::detail {

Win32SystemWindow::Win32SystemWindow(SystemEventQueue* queue) noexcept
    : queue_(queue) {}

Win32SystemWindow::~Win32SystemWindow() {
    destroy();
}

bool Win32SystemWindow::create() noexcept {
    if (hwnd_ != nullptr) {
        return true;
    }
    if (queue_ == nullptr) {
        return false;
    }
    // Top-level and never shown: a message-only (HWND_MESSAGE) window receives no broadcasts.
    hwnd_ = CreateWindowExW(WS_EX_TOOLWINDOW, kWin32WindowClassName, kWin32SystemWindowTitle,
                            WS_POPUP, 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr),
                            static_cast<Win32Peer*>(this));
    if (hwnd_ == nullptr) {
        return false;
    }
    display_notifications_ = register_win32_display_notifications(hwnd_);
    return true;
}

void Win32SystemWindow::destroy() noexcept {
    unregister_win32_display_notifications(display_notifications_);
    display_notifications_ = nullptr;
    if (hwnd_ == nullptr) {
        return;
    }
    SetWindowLongPtrW(hwnd_, GWLP_USERDATA, 0);
    if (IsWindow(hwnd_) != FALSE) {
        DestroyWindow(hwnd_);
    }
    hwnd_ = nullptr;
}

bool Win32SystemWindow::take_pending() noexcept {
    const bool pending = pending_;
    pending_ = false;
    return pending;
}

void Win32SystemWindow::record(OsEventType type, EventReason reason) noexcept {
    if (queue_ == nullptr) {
        return;
    }
    SystemEvent event;
    event.type = type;
    event.reason = reason;
    event.timestamp_ns = system_event_timestamp_ns();
    if (queue_->inject(event)) {
        pending_ = true;
    }
}

LRESULT Win32SystemWindow::win32_handle_message(HWND window, UINT message, WPARAM wparam,
                                                LPARAM lparam) {
    switch (message) {
    case WM_CLOSE:
        // As a top-level window it can be asked to close (e.g. by taskkill); only destroy() does.
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_SETTINGCHANGE:
    case WM_THEMECHANGED:
    case WM_DEVICECHANGE: {
        if (message == WM_SETTINGCHANGE && wparam == 0 && lparam != 0 &&
            std::wcscmp(reinterpret_cast<const wchar_t*>(lparam), L"Environment") == 0) {
            record(OsEventType::EnvironmentChanged, EventReason::System);
            return DefWindowProcW(window, message, wparam, lparam);
        }
        // A generic device arrival/removal (a USB volume, a port) is not a display change; the
        // monitor device interface class is what makes a hotplug a display event (ADR-023 rule 5:
        // an unrelated device is ignored, never reported as a display). A synthetic message with no
        // payload is treated as the display broadcast.
        if (message == WM_DEVICECHANGE && lparam != 0) {
            const auto* header = reinterpret_cast<const DEV_BROADCAST_HDR*>(lparam);
            if (header->dbch_devicetype != DBT_DEVTYP_DEVICEINTERFACE) {
                return DefWindowProcW(window, message, wparam, lparam);
            }
        }
        const DisplayMessage classified = classify_win32_display_message(message, wparam, lparam);
        if (!classified.handled) {
            return DefWindowProcW(window, message, wparam, lparam);
        }
        const OsEventType type = os_event_type_for(classified.event);
        if (system_event_type_is_valid(type)) {
            record(type, classified.reason);
        }
        return classified.forward ? DefWindowProcW(window, message, wparam, lparam) : 0;
    }
    default:
        // Power, session lock and other device broadcasts are received here; mapping them to
        // SystemEvents is #1849 (ADR-142 section 4, open question 5).
        return DefWindowProcW(window, message, wparam, lparam);
    }
}

} // namespace tessera::hal::detail

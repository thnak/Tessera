// SPDX-License-Identifier: MIT
//
// The Win32 process-level system-event window (ADR-142 landing 4): the platform owns one
// message-only window that records the process's display-configuration and appearance notifications
// as `SystemEvent`s into the shared ring, independent of any app window. It is created on the UI
// thread next to the one Win32 connection and destroyed with the platform.
//
// The window is registered for monitor device notifications so a hotplug is distinguishable from a
// plain mode change. `WM_POWERBROADCAST`, `WM_WTSSESSION_CHANGE` and generic `WM_DEVICECHANGE`
// messages reach the window and return to `DefWindowProcW`; mapping those to events, and their
// sources, belong to #1849 (ADR-142 open question 5). Display configuration (`WM_DISPLAYCHANGE`,
// monitor arrival/removal, work area) and appearance (`WM_SETTINGCHANGE` areas, `WM_THEMECHANGED`)
// are this landing's sources.

#pragma once

#include "win32_connection.hpp"

#include <windows.h>

namespace tessera::hal::detail {

class SystemEventQueue;

// The message-only system window's title; unique so a test can find it under HWND_MESSAGE.
inline constexpr wchar_t kWin32SystemWindowTitle[] = L"Tessera.Hal.SystemEvents";
// A message-only window receives no broadcasts, so the environment change (`WM_SETTINGCHANGE`
// "Environment", docs/specs/config-v1.md) needs a top-level window. It is never shown.
inline constexpr wchar_t kWin32BroadcastWindowTitle[] = L"Tessera.Hal.Broadcasts";

class Win32SystemWindow final : public Win32Peer {
public:
    explicit Win32SystemWindow(SystemEventQueue* queue) noexcept;
    ~Win32SystemWindow() override;

    Win32SystemWindow(const Win32SystemWindow&) = delete;
    Win32SystemWindow& operator=(const Win32SystemWindow&) = delete;

    // Creates the two windows and registers monitor device notifications. Idempotent;
    // false when the class is not registered or CreateWindowExW fails.
    bool create() noexcept;
    // Unregisters notifications and destroys the window. Safe twice and on a failed create.
    void destroy() noexcept;

    [[nodiscard]] HWND hwnd() const noexcept {
        return hwnd_;
    }
    // True once after a recorded system message since the last take; the platform pump uses it to
    // skip its wait and run the tick that drains the queue.
    [[nodiscard]] bool take_pending() noexcept;

    // Win32Peer.
    LRESULT win32_handle_message(HWND window, UINT message, WPARAM wparam, LPARAM lparam) override;
    [[nodiscard]] bool win32_has_pending_events() const override {
        return false;
    }
    void win32_request_close() override {}

private:
    SystemEventQueue* queue_ = nullptr;
    HWND hwnd_ = nullptr;
    HWND broadcast_hwnd_ = nullptr;
    HDEVNOTIFY display_notifications_ = nullptr;
    bool pending_ = false;
};

} // namespace tessera::hal::detail

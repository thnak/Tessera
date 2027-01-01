// SPDX-License-Identifier: MIT
//
// Windows back end for notifications: a notification-area balloon through `Shell_NotifyIconW`,
// which Windows 10 and 11 present as a toast (docs/specs/notifications-v1.md section 7; issue
// #1036). It works for an unpackaged app with no AppUserModelID or shortcut, which the WinRT toast
// API needs. The price: one notification at a time (a newer one replaces the shown one), no action
// buttons, no scheduling, no badge, no push.
//
// UI thread only, and that thread must run a message loop: the shell reports a tap to a hidden
// window created here. A tap is queued, announced through `wake`, and delivered by `drain`.

#pragma once

#include "tessera/appfw/notification.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

// What the back end asks of the shell. The default calls `Shell_NotifyIconW`; a test records.
enum class TrayOperation : std::uint8_t { Add, Show, Hide, Remove };

struct TrayCommand {
    TrayOperation operation = TrayOperation::Add;
    // UTF-8, already cut to what the shell keeps. `title` and `body` are empty except for Show.
    std::string tooltip;
    std::string title;
    std::string body;
    bool silent = false;
};

// The shell's callback events the back end acts on.
enum class TrayEvent : std::uint8_t { Clicked, TimedOut };

struct Win32NotificationConfig {
    // The icon's tooltip, and the title of a notification that has only a title or only a body.
    std::string app_name;
    // Requests on a channel marked `silent` are shown without sound.
    std::vector<NotificationChannel> channels;
    // Called when `drain` has something to deliver, from the window procedure.
    std::function<void()> wake;
    // Empty: the real shell.
    std::function<bool(const TrayCommand&)> shell;
    std::size_t max_activations = 16;
};

class Win32NotificationBackend final : public NotificationBackend {
public:
    explicit Win32NotificationBackend(Win32NotificationConfig config);
    // Removes the notification-area icon.
    ~Win32NotificationBackend() override;

    [[nodiscard]] std::string_view name() const noexcept override {
        return "win32-balloon";
    }
    [[nodiscard]] NotificationBackendCapabilities capabilities() const override;
    bool post(const NotificationRequest& request) override;
    // True when `id` is the notification shown now.
    bool cancel(std::string_view id) override;
    void cancel_all() override;
    bool set_badge(std::uint32_t count) override;

    // Hands the queued taps to `sink` and returns how many there were.
    std::size_t drain(const std::function<void(NotificationActivation)>& sink);

    // The window procedure's report; public so a test can stand in for the shell.
    void on_tray_event(TrayEvent event);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tessera::appfw

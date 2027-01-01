// SPDX-License-Identifier: MIT
//
// Linux desktop back end for notifications: `org.freedesktop.Notifications` over the in-tree
// `tessera::dbus` client (docs/specs/notifications-v1.md section 7; issue #1036). No libnotify, no
// glib (ADR-012). The code names only the transport seam, so the protocol is tested everywhere
// against a scripted server; only the default transport, the UNIX socket, is Linux.
//
// **Threads (ADR-021).** `post`, `cancel` and `cancel_all` only queue work: one worker thread owns
// the connection, sends the calls and parks on the socket for signals. It is joined by the
// destructor, which drops work not yet sent. A tap arrives on that thread, is queued (bounded) and
// announced through `wake`; the app then calls `drain` on the UI thread.
//
// **Delivery is asynchronous**, so `post` returns true once the request is queued. It returns false
// once the back end knows there is no bus or no notification server. A later failure of a queued
// post is counted in `failed_posts`.
//
// **Provenance.** Replies and signals are accepted only from the unique name that owns
// `org.freedesktop.Notifications` (or from the bus daemon), so another process on the session bus
// cannot answer a call or invent a tap.

#pragma once

#include "tessera/appfw/notification.hpp"
#include "tessera/dbus/address.hpp"
#include "tessera/dbus/transport.hpp"
#include "tessera/runtime/clock.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::appfw {

struct FreedesktopNotificationConfig {
    // Shown by the server as the sender.
    std::string app_name;
    // Icon theme name or file URI; empty for none.
    std::string app_icon;
    // The `.desktop` file id without the suffix, sent as the `desktop-entry` hint when set.
    std::string desktop_entry;
    // Requests on a channel marked `silent` are sent with the `suppress-sound` hint.
    std::vector<NotificationChannel> channels;
    // Makes the transport, once. Empty: the UNIX-socket transport (null off Linux: unavailable).
    std::function<std::unique_ptr<dbus::Transport>()> transport_factory;
    // Where the session bus lives. Both fields empty: read the process environment.
    dbus::SessionEnvironment environment;
    // Called from the worker thread when `drain` has something to deliver. It must only signal the
    // UI thread (post a completion, wake the loop) and must not call back into the back end.
    std::function<void()> wake;
    // False: no thread, the owner drives the back end with `step` (tests, a custom executor).
    bool start_worker = true;
    // Bounds: unsent requests, notifications still tracked for a tap, undrained taps.
    std::size_t max_queued = 32;
    std::size_t max_tracked = 128;
    std::size_t max_activations = 16;
    // Bounds on one D-Bus call: wall-clock seconds, and empty reads of `read_timeout_ms`.
    int call_seconds = 5;
    int call_polls = 200;
    int read_timeout_ms = 50;
    // The deadline clock. Null: the HAL steady clock.
    const runtime::Clock* clock = nullptr;
};

class FreedesktopNotificationBackend final : public NotificationBackend {
public:
    explicit FreedesktopNotificationBackend(FreedesktopNotificationConfig config);
    ~FreedesktopNotificationBackend() override;

    [[nodiscard]] std::string_view name() const noexcept override {
        return "freedesktop-notifications";
    }
    // No scheduling (use an app timer), no badge, no push. Actions are always accepted: a server
    // without the `actions` capability shows the notification without buttons (spec section 7).
    [[nodiscard]] NotificationBackendCapabilities capabilities() const override;
    bool post(const NotificationRequest& request) override;
    bool cancel(std::string_view id) override;
    void cancel_all() override;
    bool set_badge(std::uint32_t count) override;

    // Hands the queued taps to `sink` on the calling thread and returns how many there were.
    // Usually `[&](NotificationActivation a) { service.on_activation(std::move(a)); }`.
    std::size_t drain(const std::function<void(NotificationActivation)>& sink);

    // Connects if needed, sends everything queued, then reads the bus once, waiting up to
    // `timeout_ms`. Only for `start_worker == false`; it does nothing otherwise.
    void step(int timeout_ms);

    // Posts that were queued but that the server never accepted.
    [[nodiscard]] std::size_t failed_posts() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace tessera::appfw

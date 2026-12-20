// SPDX-License-Identifier: MIT

// The one per-process object that owns what belongs to the process and not to a window: the event
// loop, displays, system events and the window-less OS services (ADR-142). `hal::Window` keeps only
// surface and input. UI, style, layout and animation code never include this header.

#pragma once

#include "tessera/hal/appearance.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/hal/display.hpp"
#include "tessera/hal/event_source.hpp"
#include "tessera/hal/loop_client.hpp"
#include "tessera/hal/notification_host.hpp"
#include "tessera/hal/platform_desc.hpp"
#include "tessera/hal/system_event.hpp"
#include "tessera/hal/tray_host.hpp"
#include "tessera/hal/window.hpp"

#include <cstddef>
#include <cstdio>
#include <memory>
#include <span>

namespace tessera::hal {

class Compositor;

// Created, driven and destroyed on the UI thread. `wake()` and `stop()` are the only calls that
// are legal from another thread.
class Platform {
public:
    Platform() = default;
    virtual ~Platform() = default;

    Platform(const Platform&) = delete;
    Platform& operator=(const Platform&) = delete;

    // --- windows (surface and input only) ---
    [[nodiscard]] virtual std::unique_ptr<Window> create_window(const WindowDesc& desc) = 0;

    // --- the loop ---
    // Borrowed; it must outlive every run()/pump(). Pass nullptr to detach.
    virtual void set_client(LoopClient* client) = 0;
    // Owned mode: pumps until stop(), then returns. Does nothing in host-pumped mode.
    virtual void run() = 0;
    // One iteration: waits at most `timeout_seconds` (and never past the client's deadline; 0
    // polls only), drains the OS into the windows' queues, runs the registered sources, then calls
    // `LoopClient::tick()` while it answers "again". No user code runs from the wait itself.
    [[nodiscard]] virtual PumpResult pump(double timeout_seconds) = 0;
    // True when pump(infinity) blocks until something happens instead of degrading to a clamp.
    [[nodiscard]] virtual bool supports_infinite_wait() const noexcept = 0;
    virtual void stop() noexcept = 0; // any thread
    virtual void wake() noexcept = 0; // any thread; idempotent, a burst is one wake
    // The descriptor/handle a host loop adds to its own wait; signalled when Tessera needs a tick.
    [[nodiscard]] virtual WakeHandle wake_handle() const noexcept = 0;
    // The descriptor a host loop polls beside `wake_handle()` so queued input ends its wait
    // promptly instead of at `next_wait_seconds()` (issue #1852). It is the X11 connection or the
    // Wayland display fd; `{-1, nullptr}` where input is not fd-driven (Win32 dispatches through
    // the host's own message pump; the manual/stub platforms have none). The host only waits on
    // it - `run_once()`/`pump()` drains it, and reading the fd first would consume server data.
    [[nodiscard]] virtual WakeHandle input_wake_handle() const noexcept {
        return WakeHandle{};
    }
    // A full table or an unusable descriptor yields `kInvalidSourceId`.
    virtual SourceId add_source(const EventSourceDesc& desc) = 0;
    virtual void remove_source(SourceId id) noexcept = 0;

    // --- displays and appearance ---
    [[nodiscard]] virtual std::size_t displays(std::span<DisplayInfo> out) const = 0;
    [[nodiscard]] virtual AppearancePreference appearance() const noexcept = 0;

    // The process's OS-compositor object for special-surface layers (ADR-146 section 4, landing
    // 5), or null when the platform cannot express OS layers (X11, Web/Wasm) or has not built one.
    // The layer seam lives in `tessera/hal/compositor_layer.hpp`; a window owns the layers it
    // creates through it. Null is the documented "compose special surfaces in the UI target"
    // fallback, not an error.
    [[nodiscard]] virtual Compositor* compositor() noexcept {
        return nullptr;
    }

    // --- system events: drained at the tick boundary in the os-events-v1 section 3 order ---
    virtual std::size_t poll_system_events(std::span<SystemEvent> out) = 0;
    // Queues one system event for tests and embedders (ADR-142 section 4). An unstamped event is
    // stamped; a stale or non-system event is refused. Returns true when queued and wakes the loop.
    virtual bool inject_system_event(SystemEvent event) = 0;

    // --- window-less OS services ---
    [[nodiscard]] virtual Clipboard& clipboard() noexcept = 0;
    // A platform with no tray/notification implementation keeps these defaults and reports the
    // unsupported path once per platform instance (a caller that keeps probing cannot spam).
    [[nodiscard]] virtual TrayHost* tray() noexcept {
        if (!tray_unsupported_reported_) {
            tray_unsupported_reported_ = true;
            std::fputs("TESSERA_PLATFORM_UNSUPPORTED: tray is unavailable on this platform\n",
                       stderr);
        }
        return nullptr;
    }
    [[nodiscard]] virtual NotificationHost* notifications() noexcept {
        if (!notification_unsupported_reported_) {
            notification_unsupported_reported_ = true;
            std::fputs(
                "TESSERA_PLATFORM_UNSUPPORTED: notifications are unavailable on this platform\n",
                stderr);
        }
        return nullptr;
    }

private:
    bool tray_unsupported_reported_ = false;
    bool notification_unsupported_reported_ = false;
};

// Creates the process's platform: the OS backend selected by the build/runtime, or the headless
// `ManualPlatform` when `desc.headless` is set. Ownership belongs to the caller (the app entry or
// a stand-alone window driver), which creates and destroys it on the UI thread around every window.
[[nodiscard]] std::unique_ptr<Platform> create_platform(const PlatformDesc& desc = {});

} // namespace tessera::hal

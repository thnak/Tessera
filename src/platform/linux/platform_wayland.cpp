// SPDX-License-Identifier: MIT

// The Wayland process platform (ADR-142 landing 2/3): owns the one wl_display connection, the one
// wl_output registry subscription and output topology, the process wake and clipboard, and the
// process's one Linux appearance watcher. Windows borrow the connection, the outputs and the
// appearance source.

#include "appearance_state.hpp"
#include "clipboard_internal.hpp"
#include "platform_common.hpp"
#include "platform_linux.hpp"
#include "system_event_mapping.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/hal/wake_source.hpp"
#include "window_wayland.hpp"
#include "window_wayland_compositor.hpp"
#include "window_wayland_dispatch.hpp"
#include "window_wayland_output.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <poll.h>

namespace tessera::hal {
namespace {

class WaylandPlatform final : public Platform {
public:
    explicit WaylandPlatform(PlatformDesc desc)
        : desc_(desc),
          wake_(create_wake_source()),
          clipboard_(detail::create_platform_clipboard()) {
        connection_.connect();
        if (connected()) {
            (void)outputs_.connect(connection_.display());
            // The process-level OS-compositor object (ADR-146 section 7): one registry on the
            // shared display binds wl_compositor/wl_subcompositor and the optional layer protocols
            // when the platform's dispatch loop runs. Declared after the connection so it is torn
            // down before it.
            compositor_ = detail::create_wayland_compositor(connection_);
            appearance_.start();
            appearance_seen_ = appearance_.snapshot();
            appearance_generation_ = appearance_.generation();
        }
    }

    [[nodiscard]] bool connected() const noexcept {
        return connection_.display() != nullptr;
    }
    [[nodiscard]] std::unique_ptr<Window> create_window(const WindowDesc& desc) override {
        if (connection_.display() == nullptr) {
            std::fprintf(stderr, "TESSERA_WINDOW_WAYLAND_UNSUPPORTED: cannot connect to the "
                                 "Wayland compositor (WAYLAND_DISPLAY)\n");
            return nullptr;
        }
        return detail::create_wayland_window(connection_, outputs_, appearance_, desc);
    }
    void set_client(LoopClient* client) override {
        client_ = client;
    }
    void run() override {
        if (desc_.mode != LoopMode::Owned) {
            return;
        }
        while (!stop_.load(std::memory_order_acquire)) {
            (void)pump(detail::kInfinity);
        }
        stop_.store(false, std::memory_order_release);
    }
    [[nodiscard]] PumpResult pump(double timeout_seconds) override;
    [[nodiscard]] bool supports_infinite_wait() const noexcept override {
        // The clamps match the old bounded Wayland event wait (ADR-142 section 6, landing 2).
        return false;
    }
    void stop() noexcept override {
        stop_.store(true, std::memory_order_release);
        wake();
    }
    void wake() noexcept override {
        if (wake_ != nullptr) {
            wake_->wake();
        }
    }
    [[nodiscard]] WakeHandle wake_handle() const noexcept override {
        return WakeHandle{wake_ != nullptr ? wake_->file_descriptor() : -1,
                          wake_ != nullptr ? wake_->os_event() : nullptr};
    }
    // The display fd is the roundtrip source: when the compositor queues input (or any event) it
    // becomes readable, so an external host loop's wait ends on input rather than only the timeout
    // (issue #1852). `run_once()`/`pump()` performs the prepared read; the host must only poll it.
    [[nodiscard]] WakeHandle input_wake_handle() const noexcept override {
        const int fd = connection_.file_descriptor();
        return fd >= 0 ? WakeHandle{fd, nullptr} : WakeHandle{};
    }
    SourceId add_source(const EventSourceDesc& desc) override {
        return sources_.add(desc);
    }
    void remove_source(SourceId id) noexcept override {
        sources_.remove(id);
    }
    [[nodiscard]] std::size_t displays(std::span<DisplayInfo> out) const override {
        return outputs_.displays(out);
    }
    [[nodiscard]] AppearancePreference appearance() const noexcept override {
        return appearance_.snapshot();
    }
    std::size_t poll_system_events(std::span<SystemEvent> out) override {
        return events_.poll(out);
    }
    bool inject_system_event(SystemEvent event) override {
        if (!events_.inject(event)) {
            return false;
        }
        wake();
        return true;
    }
    [[nodiscard]] Clipboard& clipboard() noexcept override {
        return *clipboard_;
    }
    [[nodiscard]] Compositor* compositor() noexcept override {
        return compositor_.get();
    }

private:
    // Drains the shared output table's display-configuration changes into SystemEvents: the first
    // sync is the startup topology baseline (state, not events, like the windows' generation
    // baseline), later adds/removes/property batches publish. Also maps the one appearance source's
    // changed snapshot to ThemeChanged/ReducedMotionChanged.
    void sync_system_events() {
        std::array<detail::WaylandDisplayChange, detail::WaylandOutputs::kMaxDisplayChanges>
            changes{};
        const std::size_t count = outputs_.take_display_changes(changes);
        if (!display_baseline_) {
            display_baseline_ = true;
        } else {
            for (std::size_t index = 0; index < count; ++index) {
                SystemEvent event;
                event.type = changes[index].type;
                event.display = changes[index].display;
                event.reason = (event.type == OsEventType::DisplayAdded ||
                                event.type == OsEventType::DisplayRemoved)
                                   ? EventReason::Hotplug
                                   : EventReason::Display;
                event.timestamp_ns = detail::system_event_timestamp_ns();
                (void)events_.inject(event);
            }
        }
        const std::uint64_t generation = appearance_.generation();
        if (generation != appearance_generation_) {
            appearance_generation_ = generation;
            const AppearancePreference next = appearance_.snapshot();
            (void)detail::queue_appearance_change(events_, appearance_seen_, next,
                                                  detail::system_event_timestamp_ns());
            appearance_seen_ = next;
        }
    }
    PlatformDesc desc_;
    detail::WaylandConnection connection_;
    // The process's OS-compositor layer object (ADR-146 section 7); destroyed before the
    // connection.
    std::unique_ptr<Compositor> compositor_;
    detail::WaylandOutputs outputs_;
    std::unique_ptr<WakeSource> wake_;
    std::unique_ptr<Clipboard> clipboard_;
    detail::SourceTable sources_{};
    detail::SystemEventQueue events_{};
    detail::AppearanceState appearance_;
    std::uint64_t appearance_generation_ = 0;
    AppearancePreference appearance_seen_{};
    bool display_baseline_ = false;
    LoopClient* client_ = nullptr;
    std::atomic<bool> stop_{false};
};

PumpResult WaylandPlatform::pump(double timeout_seconds) {
    const double wait = detail::pump_wait_seconds(timeout_seconds, client_, false,
                                                  detail::kPlatformIdleClampSeconds);
    double deadline = steady_now_seconds() + wait;
    if (const double peer_next = connection_.next_deadline(); std::isfinite(peer_next)) {
        deadline = std::min(deadline, steady_now_seconds() + peer_next);
    }
    std::size_t dispatched = 0;
    connection_.dispatch_all();
    bool pending = connection_.has_pending_events();
    if (pending) {
        deadline = steady_now_seconds();
    }

    const int wake_fd = wake_ != nullptr ? wake_->file_descriptor() : -1;
    const int display_fd = connection_.file_descriptor();
    const auto* slots = sources_.slots();
    bool first_pass = true;
    for (;;) {
        const double remaining = seconds_until(steady_now_seconds(), deadline);
        if (!first_pass && !pending && remaining <= 0.0) {
            break;
        }
        first_pass = false;
        if (!pending) {
            const detail::WaylandConnection::PrepareState state = connection_.prepare_read();
            if (state == detail::WaylandConnection::PrepareState::Lost) {
                connection_.dispatch_all();
                break;
            }
            if (state == detail::WaylandConnection::PrepareState::Ready) {
                connection_.dispatch_all();
                pending = connection_.has_pending_events();
                continue;
            }
            if (remaining <= 0.0) {
                connection_.cancel_read();
                connection_.dispatch_all();
                break;
            }
        }
        std::array<pollfd, detail::SourceTable::capacity() + 2> fds{};
        nfds_t count = 0;
        if (wake_fd >= 0) {
            fds[count++] = pollfd{wake_fd, POLLIN, 0};
        }
        if (display_fd >= 0 && !pending) {
            fds[count++] = pollfd{display_fd, POLLIN, 0};
        }
        for (std::size_t index = 0; index < detail::SourceTable::capacity(); ++index) {
            if (slots[index].id != kInvalidSourceId && slots[index].desc.fd >= 0) {
                fds[count++] = pollfd{slots[index].desc.fd, POLLIN, 0};
            }
        }
        const double poll_remaining = seconds_until(steady_now_seconds(), deadline);
        int milliseconds = 0;
        if (!pending && poll_remaining > 0.0) {
            const double wait_ms = std::max(1.0, std::ceil(poll_remaining * 1000.0));
            milliseconds =
                wait_ms >= static_cast<double>(INT_MAX) ? INT_MAX : static_cast<int>(wait_ms);
        }
        const int result = ::poll(fds.data(), count, milliseconds);
        if (result < 0) {
            if (!pending) {
                connection_.cancel_read();
            }
            if (errno == EINTR) {
                continue;
            }
            break;
        }
        bool display_ready = false;
        bool wake_ready = false;
        for (nfds_t index = 0; index < count; ++index) {
            if (fds[index].revents == 0) {
                continue;
            }
            if (wake_fd >= 0 && fds[index].fd == wake_fd && (fds[index].revents & POLLIN) != 0) {
                wake_ready = true;
                continue;
            }
            if (display_fd >= 0 && fds[index].fd == display_fd) {
                display_ready = true;
                continue;
            }
            for (std::size_t slot = 0; slot < detail::SourceTable::capacity(); ++slot) {
                if (slots[slot].id != kInvalidSourceId && slots[slot].desc.fd == fds[index].fd &&
                    (fds[index].revents & (POLLIN | POLLERR | POLLHUP)) != 0) {
                    slots[slot].desc.on_ready(slots[slot].desc.user);
                    ++dispatched;
                }
            }
        }
        if (pending) {
            // The poll was a zero-time readiness check; there was no prepared wayland read.
            if (wake_ready && wake_ != nullptr) {
                wake_->drain();
            }
            break;
        }
        if (display_ready) {
            if (!connection_.finish_read(true)) {
                connection_.dispatch_all();
                break;
            }
        } else {
            connection_.cancel_read();
        }
        if (wake_ready && wake_ != nullptr) {
            wake_->drain();
        }
        connection_.dispatch_all();
        if (result == 0 || display_ready || wake_ready || dispatched > 0 ||
            connection_.has_pending_events()) {
            break;
        }
    }
    sync_system_events();
    return detail::run_client_ticks(client_, dispatched);
}

} // namespace

std::unique_ptr<Platform> make_wayland_platform(const PlatformDesc& desc, bool* connected) {
    auto platform = std::make_unique<WaylandPlatform>(desc);
    if (connected != nullptr) {
        *connected = platform->connected();
    }
    return platform;
}

} // namespace tessera::hal

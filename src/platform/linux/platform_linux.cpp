// SPDX-License-Identifier: MIT

// Linux platform selection and the X11 platform implementation (ADR-142 landing 2). One instance
// owns one X11 Display (or one Wayland wl_display); the selection order is the one window_linux.cpp
// documented before the loop moved process-level: TESSERA_WINDOW_BACKEND pins, WAYLAND_DISPLAY
// selects Wayland with an X11 fallback, otherwise X11.

#include "platform_common.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/hal/wake_source.hpp"

#if defined(TESSERA_HAS_X11)
#include "window_x11.hpp"
#include "x11_connection.hpp"
#include "x11_display.hpp"
#endif
#if defined(TESSERA_HAS_WAYLAND)
#include "window_wayland.hpp"
#include "window_wayland_dispatch.hpp"
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <memory>
#include <poll.h>
#include <string_view>

namespace tessera::hal {

std::unique_ptr<Platform> make_stub_platform(const PlatformDesc& desc);

namespace {

#if defined(TESSERA_HAS_WAYLAND)
bool env_set(const char* name) {
    const char* value = std::getenv(name);
    return value != nullptr && value[0] != '\0';
}
#endif

enum class ForcedBackend : std::uint8_t { Auto, X11, Wayland };

ForcedBackend forced_backend() {
    const char* value = std::getenv("TESSERA_WINDOW_BACKEND");
    if (value == nullptr) {
        return ForcedBackend::Auto;
    }
    if (std::string_view(value) == "x11") {
        return ForcedBackend::X11;
    }
    if (std::string_view(value) == "wayland") {
        return ForcedBackend::Wayland;
    }
    return ForcedBackend::Auto;
}

#if defined(TESSERA_HAS_X11)
class X11Platform final : public Platform {
public:
    explicit X11Platform(PlatformDesc desc)
        : desc_(desc),
          wake_(create_wake_source()),
          clipboard_(create_native_clipboard()) {}

    [[nodiscard]] std::unique_ptr<Window> create_window(const WindowDesc& desc) override {
        if (!connection_.valid()) {
            return nullptr;
        }
        return detail::create_x11_window(connection_, desc);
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
    [[nodiscard]] PumpResult pump(double timeout_seconds) override {
        const double timeout = detail::sanitize_wait(timeout_seconds);
        double deadline =
            std::isfinite(timeout) ? steady_now_seconds() + timeout : detail::kInfinity;
        if (client_ != nullptr) {
            const double next = detail::sanitize_deadline(client_->next_deadline_seconds());
            deadline = std::min(deadline, steady_now_seconds() + next);
        }
        connection_.pump_events();
        bool pending = connection_.has_pending_events();
        if (pending) {
            deadline = steady_now_seconds();
        }

        std::size_t dispatched = 0;
        for (;;) {
            const double remaining = seconds_until(steady_now_seconds(), deadline);
            const bool infinite = std::isinf(deadline);
            if (!pending && !infinite && remaining <= 0.0) {
                break;
            }
            std::array<pollfd, detail::SourceTable::capacity() + 2> fds{};
            nfds_t count = 0;
            const int wake_fd = wake_ != nullptr ? wake_->file_descriptor() : -1;
            if (wake_fd >= 0) {
                fds[count++] = pollfd{wake_fd, POLLIN, 0};
            }
            const int display_fd = connection_.file_descriptor();
            if (display_fd >= 0) {
                fds[count++] = pollfd{display_fd, POLLIN, 0};
            }
            const auto* slots = sources_.slots();
            for (std::size_t index = 0; index < detail::SourceTable::capacity(); ++index) {
                if (slots[index].id != kInvalidSourceId && slots[index].desc.fd >= 0) {
                    fds[count++] = pollfd{slots[index].desc.fd, POLLIN, 0};
                }
            }
            int milliseconds = 0;
            if (!pending && !infinite) {
                const double wait_ms = std::max(1.0, std::ceil(remaining * 1000.0));
                milliseconds =
                    wait_ms >= static_cast<double>(INT_MAX) ? INT_MAX : static_cast<int>(wait_ms);
            } else if (infinite) {
                milliseconds = -1;
            } else {
                milliseconds = 0;
            }
            const int result = ::poll(fds.data(), count, milliseconds);
            if (result < 0) {
                if (errno == EINTR) {
                    if (pending || infinite) {
                        continue;
                    }
                    if (seconds_until(steady_now_seconds(), deadline) <= 0.0) {
                        break;
                    }
                    continue;
                }
                break;
            }
            if (result == 0) {
                connection_.pump_events();
                break;
            }
            bool wake_ready = false;
            bool display_ready = false;
            for (nfds_t index = 0; index < count; ++index) {
                if (fds[index].revents == 0) {
                    continue;
                }
                if (wake_fd >= 0 && fds[index].fd == wake_fd &&
                    (fds[index].revents & POLLIN) != 0) {
                    wake_ready = true;
                    continue;
                }
                if (fds[index].fd == display_fd) {
                    display_ready = true;
                    continue;
                }
                // Source descriptor: run its callback at this pump boundary.
                for (std::size_t slot = 0; slot < detail::SourceTable::capacity(); ++slot) {
                    if (slots[slot].id != kInvalidSourceId &&
                        slots[slot].desc.fd == fds[index].fd &&
                        (fds[index].revents & (POLLIN | POLLERR | POLLHUP)) != 0) {
                        slots[slot].desc.on_ready(slots[slot].desc.user);
                        ++dispatched;
                    }
                }
            }
            if (wake_ready && wake_ != nullptr) {
                wake_->drain();
                // A wake is Tessera work (a completion was posted): drain it on this thread at the
                // tick boundary without parking again. No normalized window event is required.
                pending = true;
                break;
            }
            if (display_ready) {
                connection_.pump_events();
                if (connection_.has_pending_events()) {
                    pending = true;
                }
                if (pending) {
                    break;
                }
                continue;
            }
            if (dispatched > 0 || pending) {
                break;
            }
        }
        return detail::run_client_ticks(client_, dispatched);
    }
    [[nodiscard]] bool supports_infinite_wait() const noexcept override {
        return true;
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
    SourceId add_source(const EventSourceDesc& desc) override {
        return sources_.add(desc);
    }
    void remove_source(SourceId id) noexcept override {
        sources_.remove(id);
    }
    [[nodiscard]] std::size_t displays(std::span<DisplayInfo> out) const override {
        return connection_.displays(out);
    }
    [[nodiscard]] AppearancePreference appearance() const noexcept override {
        return assumed_appearance();
    }
    std::size_t poll_system_events(std::span<SystemEvent>) override {
        return 0;
    }
    [[nodiscard]] Clipboard& clipboard() noexcept override {
        return *clipboard_;
    }

private:
    PlatformDesc desc_;
    detail::X11Connection connection_;
    std::unique_ptr<WakeSource> wake_;
    std::unique_ptr<Clipboard> clipboard_;
    detail::SourceTable sources_{};
    LoopClient* client_ = nullptr;
    std::atomic<bool> stop_{false};
};
#endif

#if defined(TESSERA_HAS_WAYLAND)
class WaylandPlatform final : public Platform {
public:
    explicit WaylandPlatform(PlatformDesc desc)
        : desc_(desc),
          wake_(create_wake_source()),
          clipboard_(create_native_clipboard()) {
        connection_.connect();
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
        return detail::create_wayland_window(connection_, desc);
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
    SourceId add_source(const EventSourceDesc& desc) override {
        return sources_.add(desc);
    }
    void remove_source(SourceId id) noexcept override {
        sources_.remove(id);
    }
    [[nodiscard]] std::size_t displays(std::span<DisplayInfo> out) const override {
        // Per-window output binding remains on Window::displays until landing 3.
        (void)out;
        return 0;
    }
    [[nodiscard]] AppearancePreference appearance() const noexcept override {
        return assumed_appearance();
    }
    std::size_t poll_system_events(std::span<SystemEvent>) override {
        return 0;
    }
    [[nodiscard]] Clipboard& clipboard() noexcept override {
        return *clipboard_;
    }

private:
    PlatformDesc desc_;
    detail::WaylandConnection connection_;
    std::unique_ptr<WakeSource> wake_;
    std::unique_ptr<Clipboard> clipboard_;
    detail::SourceTable sources_{};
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
    return detail::run_client_ticks(client_, dispatched);
}

#endif

} // namespace

std::unique_ptr<Platform> make_linux_platform(const PlatformDesc& desc) {
    switch (forced_backend()) {
    case ForcedBackend::Wayland:
#if defined(TESSERA_HAS_WAYLAND)
        return std::make_unique<WaylandPlatform>(desc);
#else
        return make_stub_platform(desc);
#endif
    case ForcedBackend::X11:
#if defined(TESSERA_HAS_X11)
        return std::make_unique<X11Platform>(desc);
#else
        return make_stub_platform(desc);
#endif
    case ForcedBackend::Auto:
        break;
    }
#if defined(TESSERA_HAS_WAYLAND)
    if (env_set("WAYLAND_DISPLAY")) {
        auto wayland = std::make_unique<WaylandPlatform>(desc);
        if (wayland->connected()) {
            return wayland;
        }
        std::fprintf(stderr, "TESSERA_WINDOW_WAYLAND_UNSUPPORTED: cannot connect to the Wayland "
                             "compositor (WAYLAND_DISPLAY)\n");
    }
#endif
#if defined(TESSERA_HAS_X11)
    return std::make_unique<X11Platform>(desc);
#else
    return make_stub_platform(desc);
#endif
}

} // namespace tessera::hal

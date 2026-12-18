// SPDX-License-Identifier: MIT

// The X11 process platform (ADR-142 landing 2/3): owns the one Display connection, the one RandR
// display-change subscription, the process wake and clipboard, and the process's one Linux
// appearance watcher. Windows borrow the connection and the appearance source.

#include "appearance_state.hpp"
#include "platform_common.hpp"
#include "platform_linux.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/hal/wake_source.hpp"
#include "window_x11.hpp"
#include "x11_connection.hpp"
#include "x11_display.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cerrno>
#include <climits>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>
#include <poll.h>

namespace tessera::hal {
namespace {

class X11Platform final : public Platform {
public:
    explicit X11Platform(PlatformDesc desc)
        : desc_(desc),
          wake_(create_wake_source()),
          clipboard_(create_native_clipboard()) {
        if (connection_.valid()) {
            // One RandR notification mask on the process's one Display connection; the connection
            // broadcasts root events to every window (ADR-142 landing 3).
            detail::subscribe_x11_display_events(connection_.display(), connection_.root());
            appearance_.start();
        }
    }

    [[nodiscard]] std::unique_ptr<Window> create_window(const WindowDesc& desc) override {
        if (!connection_.valid()) {
            return nullptr;
        }
        return detail::create_x11_window(connection_, appearance_, desc);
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

private:
    PlatformDesc desc_;
    detail::X11Connection connection_;
    std::unique_ptr<WakeSource> wake_;
    std::unique_ptr<Clipboard> clipboard_;
    detail::SourceTable sources_{};
    detail::SystemEventQueue events_{};
    detail::AppearanceState appearance_;
    LoopClient* client_ = nullptr;
    std::atomic<bool> stop_{false};
};

} // namespace

std::unique_ptr<Platform> make_x11_platform(const PlatformDesc& desc) {
    return std::make_unique<X11Platform>(desc);
}

} // namespace tessera::hal

// SPDX-License-Identifier: MIT

// The Win32 process platform (ADR-142 landing 2): owns the one window class and message pump, the
// wake event, the source wait and the process clipboard. Windows borrow the connection; the loop
// parks in one MsgWaitForMultipleObjectsEx(INFINITE) when settled.

#include "clipboard_internal.hpp"
#include "platform_common.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/hal/wake_source.hpp"
#include "win32_connection.hpp"
#include "win32_handle.hpp"
#include "win32_system_window.hpp"
#include "win32_window.hpp"
#include "window_display_win.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <climits>
#include <cmath>
#include <cstdint>
#include <limits>
#include <memory>

namespace tessera::hal {
namespace {

class Win32Platform final : public Platform {
public:
    explicit Win32Platform(PlatformDesc desc)
        : desc_(desc),
          wake_(create_wake_source()),
          clipboard_(detail::create_platform_clipboard()),
          system_window_(&events_) {
        if (connection_.valid()) {
            (void)system_window_.create();
        }
        // A wait timeout counts in scheduler ticks (15.6 ms by default), so a frame deadline needs
        // its own timer. Null before Windows 10 1803: the wait falls back to the timeout.
        deadline_timer_ = platform::windows::UniqueHandle(CreateWaitableTimerExW(
            nullptr, nullptr, CREATE_WAITABLE_TIMER_HIGH_RESOLUTION, TIMER_ALL_ACCESS));
    }

    [[nodiscard]] std::unique_ptr<Window> create_window(const WindowDesc& desc) override {
        if (!connection_.valid()) {
            return nullptr;
        }
        return detail::create_win32_window(connection_, desc);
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
        const double wait =
            detail::pump_wait_seconds(timeout_seconds, client_, true, detail::kInfinity);
        const double started = steady_now_seconds();
        const double deadline = std::isfinite(wait) ? started + wait : detail::kInfinity;

        // Messages and already-pumped events are state on the thread: drain them before waiting so
        // a pending event never sleeps through a wait.
        connection_.pump_events();
        bool pending = connection_.has_pending_events() || system_window_.take_pending();
        std::size_t dispatched = 0;
        if (!pending && wait > 0.0) {
            // The wake event, one per source and the deadline timer.
            std::array<HANDLE, detail::SourceTable::capacity() + 2> handles{};
            DWORD handle_count = 0;
            const HANDLE wake_handle =
                static_cast<HANDLE>(wake_ != nullptr ? wake_->os_event() : nullptr);
            if (wake_handle != nullptr) {
                handles[handle_count++] = wake_handle;
            }
            const auto* slots = sources_.slots();
            std::array<std::size_t, detail::SourceTable::capacity()> slot_for_handle{};
            for (std::size_t index = 0; index < detail::SourceTable::capacity(); ++index) {
                if (slots[index].id == kInvalidSourceId || slots[index].desc.os_handle == nullptr) {
                    continue;
                }
                slot_for_handle[handle_count] = index;
                handles[handle_count++] = static_cast<HANDLE>(slots[index].desc.os_handle);
            }
            const bool timed = deadline_timer_ && std::isfinite(deadline) &&
                               arm_deadline_timer(seconds_until(started, deadline));
            const DWORD timer_index = handle_count;
            if (timed) {
                handles[handle_count++] = deadline_timer_.get();
            }
            for (;;) {
                const double remaining = seconds_until(steady_now_seconds(), deadline);
                DWORD milliseconds = 0;
                if (!std::isfinite(deadline) || (timed && remaining > 0.0)) {
                    milliseconds = INFINITE;
                } else if (remaining > 0.0) {
                    const double wait_ms = std::max(1.0, std::ceil(remaining * 1000.0));
                    milliseconds = wait_ms >= static_cast<double>(INFINITE - 1)
                                       ? INFINITE - 1
                                       : static_cast<DWORD>(wait_ms);
                }
                const DWORD result = MsgWaitForMultipleObjectsEx(
                    handle_count, handle_count > 0 ? handles.data() : nullptr, milliseconds,
                    QS_ALLINPUT, MWMO_INPUTAVAILABLE);
                if (result == WAIT_TIMEOUT || (timed && result == WAIT_OBJECT_0 + timer_index)) {
                    connection_.pump_events();
                    pending = connection_.has_pending_events() || system_window_.take_pending();
                    break;
                }
                if (result == WAIT_OBJECT_0 + handle_count) { // QS_ALLINPUT
                    connection_.pump_events();
                    pending = connection_.has_pending_events() || system_window_.take_pending();
                    if (pending || dispatched > 0) {
                        break;
                    }
                    if (std::isfinite(deadline) &&
                        seconds_until(steady_now_seconds(), deadline) <= 0.0) {
                        break;
                    }
                    continue;
                }
                if (result >= WAIT_OBJECT_0 && result < WAIT_OBJECT_0 + handle_count) {
                    const DWORD index = result - WAIT_OBJECT_0;
                    if (wake_handle != nullptr && index == 0) {
                        if (wake_ != nullptr) {
                            wake_->drain();
                        }
                        pending = true;
                        break;
                    }
                    const std::size_t slot = slot_for_handle[index];
                    if (slots[slot].id != kInvalidSourceId &&
                        slots[slot].desc.on_ready != nullptr) {
                        slots[slot].desc.on_ready(slots[slot].desc.user);
                        ++dispatched;
                    }
                    break;
                }
                break;
            }
        } else if (!pending) {
            connection_.pump_events();
            pending = connection_.has_pending_events() || system_window_.take_pending();
            (void)pending;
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
        return detail::query_win32_displays(out);
    }
    [[nodiscard]] AppearancePreference appearance() const noexcept override {
        return detail::query_win32_appearance();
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
    // One-shot, relative (negative) due time in 100 ns units.
    bool arm_deadline_timer(double seconds) noexcept {
        LARGE_INTEGER due{};
        due.QuadPart = -static_cast<LONGLONG>(std::max(seconds, 0.0) * 1.0e7);
        return SetWaitableTimerEx(deadline_timer_.get(), &due, 0, nullptr, nullptr, nullptr, 0) !=
               0;
    }

    PlatformDesc desc_;
    platform::windows::UniqueHandle deadline_timer_;
    detail::Win32Connection connection_;
    std::unique_ptr<WakeSource> wake_;
    std::unique_ptr<Clipboard> clipboard_;
    detail::SourceTable sources_{};
    detail::SystemEventQueue events_{};
    detail::Win32SystemWindow system_window_;
    LoopClient* client_ = nullptr;
    std::atomic<bool> stop_{false};
};

} // namespace

std::unique_ptr<Platform> make_win32_platform(const PlatformDesc& desc) {
    return std::make_unique<Win32Platform>(desc);
}

} // namespace tessera::hal

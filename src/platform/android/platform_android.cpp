// SPDX-License-Identifier: MIT

// The Android process platform (ADR-142 landing 2). Android has no OS-source loop a native process
// can wait on: the host owns the Activity and reports surface, input and lifecycle events through
// the window. The platform is therefore a condition-variable wait joined with the cross-thread
// wake, ticked from the render thread's `run()`, and it adopts the host's ANativeWindow* through
// `WindowDesc::surface`.

#include "clipboard_internal.hpp"
#include "platform_common.hpp"
#include "tessera/hal/platform.hpp"
#include "window_android.hpp"

#include <algorithm>
#include <android/native_window.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <memory>
#include <mutex>
#include <poll.h>

namespace tessera::hal {
namespace {

class AndroidPlatform final : public Platform {
public:
    explicit AndroidPlatform(PlatformDesc desc)
        : desc_(desc),
          clipboard_(detail::create_platform_clipboard()) {}

    [[nodiscard]] std::unique_ptr<Window> create_window(const WindowDesc& desc) override {
        if (!desc.surface.valid()) {
            return nullptr;
        }
        return create_android_window(static_cast<ANativeWindow*>(desc.surface.token), desc,
                                     desc.dpi_scale, this);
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
        if (wait > 0.0) {
            std::unique_lock lock(mutex_);
            if (std::isfinite(wait)) {
                cv_.wait_for(lock, std::chrono::duration<double>(wait),
                             [this] { return signalled_ || stop_.load(); });
            } else {
                cv_.wait(lock, [this] { return signalled_ || stop_.load(); });
            }
            signalled_ = false;
        } else {
            std::lock_guard lock(mutex_);
            signalled_ = false;
        }
        const std::size_t dispatched = run_ready_sources();
        return detail::run_client_ticks(client_, dispatched);
    }
    [[nodiscard]] bool supports_infinite_wait() const noexcept override {
        // The condition-variable wait has no OS handle deadline: a settled loop waits unbounded on
        // the wake, exactly like the manual platform.
        return true;
    }
    void stop() noexcept override {
        stop_.store(true, std::memory_order_release);
        wake();
    }
    void wake() noexcept override {
        {
            const std::lock_guard lock(mutex_);
            signalled_ = true;
        }
        cv_.notify_all();
    }
    [[nodiscard]] WakeHandle wake_handle() const noexcept override {
        return {};
    }
    SourceId add_source(const EventSourceDesc& desc) override {
        return sources_.add(desc);
    }
    void remove_source(SourceId id) noexcept override {
        sources_.remove(id);
    }
    [[nodiscard]] std::size_t displays(std::span<DisplayInfo>) const override {
        return 0;
    }
    [[nodiscard]] AppearancePreference appearance() const noexcept override {
        return assumed_appearance();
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
    // Android has no selectable OS fd wait; fd sources are polled at zero timeout when a pump runs.
    std::size_t run_ready_sources() noexcept {
        const auto* slots = sources_.slots();
        std::size_t ran = 0;
        for (std::size_t index = 0; index < detail::SourceTable::capacity(); ++index) {
            if (slots[index].id == kInvalidSourceId || slots[index].desc.fd < 0) {
                continue;
            }
            pollfd descriptor{};
            descriptor.fd = slots[index].desc.fd;
            descriptor.events = POLLIN;
            if (::poll(&descriptor, 1, 0) > 0 &&
                (descriptor.revents & (POLLIN | POLLERR | POLLHUP)) != 0) {
                slots[index].desc.on_ready(slots[index].desc.user);
                ++ran;
            }
        }
        return ran;
    }

    PlatformDesc desc_;
    LoopClient* client_ = nullptr;
    std::atomic<bool> stop_{false};
    std::mutex mutex_;
    std::condition_variable cv_;
    bool signalled_ = false;
    detail::SourceTable sources_{};
    detail::SystemEventQueue events_{};
    std::unique_ptr<Clipboard> clipboard_;
};

} // namespace

std::unique_ptr<Platform> make_android_platform(const PlatformDesc& desc) {
    return std::make_unique<AndroidPlatform>(desc);
}

} // namespace tessera::hal

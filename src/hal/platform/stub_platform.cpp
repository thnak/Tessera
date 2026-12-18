// SPDX-License-Identifier: MIT

// The fallback platform for a build with no OS window backend (a stub lane, a server build). It
// implements the loop rules with the bounded clamp and reports no windows.

#include "platform_common.hpp"
#include "tessera/hal/clipboard.hpp"
#include "tessera/hal/platform.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>

namespace tessera::hal {
namespace {

class StubPlatform final : public Platform {
public:
    explicit StubPlatform(PlatformDesc desc)
        : desc_(desc) {}

    [[nodiscard]] std::unique_ptr<Window> create_window(const WindowDesc&) override {
        return nullptr;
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
        const double wait = detail::pump_wait_seconds(timeout_seconds, client_, false,
                                                      detail::kPlatformIdleClampSeconds);
        if (wait > 0.0) {
            std::unique_lock lock(mutex_);
            cv_.wait_for(lock, std::chrono::duration<double>(wait),
                         [this] { return signalled_ || stop_.load(); });
            signalled_ = false;
        } else {
            std::lock_guard lock(mutex_);
            signalled_ = false;
        }
        return detail::run_client_ticks(client_, 0);
    }
    [[nodiscard]] bool supports_infinite_wait() const noexcept override {
        return false;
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
        return clipboard_;
    }

private:
    PlatformDesc desc_;
    LoopClient* client_ = nullptr;
    std::atomic<bool> stop_{false};
    std::mutex mutex_;
    std::condition_variable cv_;
    bool signalled_ = false;
    detail::SourceTable sources_{};
    detail::SystemEventQueue events_{};
    UnsupportedClipboard clipboard_;
};

} // namespace

std::unique_ptr<Platform> make_stub_platform(const PlatformDesc& desc) {
    return std::make_unique<StubPlatform>(desc);
}

} // namespace tessera::hal

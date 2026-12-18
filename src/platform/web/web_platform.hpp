// SPDX-License-Identifier: MIT

// The process-level web platform (ADR-142 landing 2): HostPumped, driven by the browser's
// requestAnimationFrame instead of blocking a thread. The host calls the rAF callback
// (WebHost::on_frame_callback), which sets the frame timestamp and pumps one step; `run()` is not
// available, `wake()` asks the page for one coalesced frame, and a parked page requests neither a
// frame nor a timer. It is pure C++ (no Emscripten dependency) so the scheduling rules run in host
// unit tests, like `WebHost` itself.

#pragma once

#include "tessera/hal/platform.hpp"
#include "tessera/runtime/runtime_loop.hpp"
#include "web_frame_scheduler.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>

namespace tessera::hal {

class Clipboard;

namespace detail {
class SystemEventQueue;
}

namespace web {

// The two things the host asks the page to do. Plain function pointers: the page imports are
// free functions and the host never owns a callback object.
struct WebHostCallbacks {
    void (*request_frame)(void* user) = nullptr;
    void (*wake_after)(void* user, double seconds) = nullptr;
    void* user = nullptr;
};

// What the app's frame step reports back after one `RuntimeLoop::tick` and its work.
struct WebFrameResult {
    runtime::RuntimeTick tick;
    double timer_wait_seconds = runtime::kNoDeadline;
};

using WebFrameFn = WebFrameResult (*)(void* user, double now_seconds);

class WebPlatform final : public Platform {
public:
    explicit WebPlatform(WebHostCallbacks callbacks = {},
                         PlatformDesc desc = PlatformDesc{LoopMode::HostPumped, false});
    ~WebPlatform() override;

    // --- Platform ---
    [[nodiscard]] std::unique_ptr<Window> create_window(const WindowDesc& desc) override;
    void set_client(LoopClient* client) override;
    // There is no owned OS loop on the web; `run()` is never a blocking call.
    void run() override;
    // The requestAnimationFrame callback body. Never blocks: the timeout is advisory because time
    // is driven by the page's rAF timestamp, not by sleeping this thread.
    [[nodiscard]] PumpResult pump(double timeout_seconds) override;
    [[nodiscard]] bool supports_infinite_wait() const noexcept override;
    void stop() noexcept override;
    void wake() noexcept override;
    [[nodiscard]] WakeHandle wake_handle() const noexcept override;
    SourceId add_source(const EventSourceDesc& desc) override;
    void remove_source(SourceId id) noexcept override;
    [[nodiscard]] std::size_t displays(std::span<DisplayInfo> out) const override;
    [[nodiscard]] AppearancePreference appearance() const noexcept override;
    std::size_t poll_system_events(std::span<SystemEvent> out) override;
    bool inject_system_event(SystemEvent event) override;
    [[nodiscard]] Clipboard& clipboard() noexcept override;

    // --- host bridge ---
    // The app's frame step (the Web driver or a smoke sample). Null falls back to ticking a
    // registered `LoopClient` in `pump`, which is what the platform loop tests exercise.
    void set_frame_step(WebFrameFn fn, void* user);
    // The browser's requestAnimationFrame callback: records the timestamp and runs one frame step.
    void frame_callback(double timestamp_ms);
    // Input, resize, completion or wake: ask the page for one coalesced frame when visible.
    bool notify_activity();
    // Page visibility lifecycle. Returns true when a repaint frame was requested now.
    bool set_visible(bool visible);
    [[nodiscard]] const FrameCallbackScheduler& scheduler() const noexcept {
        return scheduler_;
    }
    [[nodiscard]] bool callback_outstanding() const noexcept {
        return scheduler_.callback_outstanding();
    }
    [[nodiscard]] LoopMode mode() const noexcept {
        return desc_.mode;
    }

private:
    struct SourceSlot {
        EventSourceDesc desc{};
        SourceId id = kInvalidSourceId;
    };

    [[nodiscard]] bool request_frame();
    void finish_decision(const FrameDecision& decision);
    std::size_t run_ready_sources() noexcept;

    WebHostCallbacks callbacks_;
    PlatformDesc desc_;
    FrameCallbackScheduler scheduler_;
    LoopClient* client_ = nullptr;
    WebFrameFn frame_fn_ = nullptr;
    void* frame_user_ = nullptr;
    double frame_time_seconds_ = 0.0;
    std::array<SourceSlot, 16> sources_{};
    SourceId next_source_id_ = 1;
    std::atomic<bool> stop_{false};
    std::unique_ptr<detail::SystemEventQueue> events_;
    std::unique_ptr<Clipboard> clipboard_;
};

} // namespace web
} // namespace tessera::hal

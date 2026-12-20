// SPDX-License-Identifier: MIT

// The headless, deterministic `hal::Platform` (ADR-142 section 6, landing 1): no OS connection,
// time from a `runtime::ManualClock`, system events injected by the test. It is the loop the fake
// HAL and the harness run on, and the oracle the real platforms are held to.
//
// Time model. A finite wait never sleeps: with nothing ready, `pump` advances the manual clock by
// the wait and returns, so a test steps simulated time exactly. An infinite wait (no client
// deadline and an infinite timeout) really blocks on the wake until `wake()`, `stop()`,
// `signal_source()` or `inject_system_event()` arrives, because nothing else can end it.

#pragma once

#include "tessera/hal/manual_compositor.hpp"
#include "tessera/hal/manual_wake.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/hal/platform_desc.hpp"
#include "tessera/runtime/clock.hpp"

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

namespace tessera::hal {

// The system-event ring and the source table are fixed-size: a full ring drops its oldest event
// and counts it, a full table refuses the registration.
inline constexpr std::size_t kMaxSystemEvents = 64;
inline constexpr std::size_t kMaxLoopSources = 16;
// One pump never runs more ticks than this, so a client that always answers "again" cannot starve
// a host loop; the rest resume on the next pump, which then reports a zero deadline.
inline constexpr std::size_t kMaxTicksPerPump = 16;

class ManualPlatform final : public Platform {
public:
    using WindowFactory = std::function<std::unique_ptr<Window>(const WindowDesc&)>;

    explicit ManualPlatform(runtime::ManualClock& clock,
                            PlatformDesc desc = PlatformDesc{LoopMode::Owned, true});
    // Owns a steady-rate manual clock; the factory's headless form uses this.
    explicit ManualPlatform(PlatformDesc desc);
    ~ManualPlatform() override;

    // The default factory creates nothing (a headless platform has no OS windows) and returns
    // nullptr; a harness installs one that builds its own window double.
    void set_window_factory(WindowFactory factory);
    [[nodiscard]] std::unique_ptr<Window> create_window(const WindowDesc& desc) override;

    void set_client(LoopClient* client) override;
    void run() override;
    [[nodiscard]] PumpResult pump(double timeout_seconds) override;
    [[nodiscard]] bool supports_infinite_wait() const noexcept override {
        return true;
    }
    void stop() noexcept override;
    void wake() noexcept override;
    [[nodiscard]] WakeHandle wake_handle() const noexcept override;
    // The deterministic wake this platform parks on (issue #1852): signal a copy from any thread
    // (a test, a headless integration's producer) to end a `pump()`/park without wall time. It has
    // no OS handle; the loop joins it through `pump()` or `wait_until()`.
    [[nodiscard]] ManualWakeHandle manual_wake() const noexcept {
        return wake_;
    }
    SourceId add_source(const EventSourceDesc& desc) override;
    void remove_source(SourceId id) noexcept override;
    // Marks a source readable and wakes the loop; the next pump runs its callback once. Any thread.
    void signal_source(SourceId id) noexcept;

    [[nodiscard]] std::size_t displays(std::span<DisplayInfo> out) const override;
    [[nodiscard]] AppearancePreference appearance() const noexcept override;
    void set_displays(std::span<const DisplayInfo> displays) noexcept;
    void set_appearance(const AppearancePreference& appearance) noexcept;

    // The deterministic OS-compositor fake (ADR-146 section 4, landing 5): records every layer call
    // and produces the seam's canonical z-order. Never null.
    [[nodiscard]] Compositor* compositor() noexcept override {
        return &compositor_;
    }
    [[nodiscard]] ManualCompositor& manual_compositor() noexcept {
        return compositor_;
    }

    // Queues one system event and wakes the loop. Any thread. An unstamped event (sequence 0) is
    // stamped; a stale or non-system event is refused and counted. Returns true when queued.
    bool inject_system_event(SystemEvent event) noexcept override;
    std::size_t poll_system_events(std::span<SystemEvent> out) override;
    [[nodiscard]] std::size_t dropped_system_events() const noexcept;
    [[nodiscard]] std::size_t rejected_system_events() const noexcept;

    [[nodiscard]] Clipboard& clipboard() noexcept override {
        return clipboard_;
    }

    [[nodiscard]] LoopMode mode() const noexcept {
        return desc_.mode;
    }
    [[nodiscard]] std::size_t tick_count() const noexcept {
        return tick_count_;
    }

private:
    struct Source {
        EventSourceDesc desc;
        SourceId id = kInvalidSourceId;
        std::atomic<bool> signalled{false};
    };

    void park(double wait_seconds);
    std::size_t run_ready_sources() noexcept;

    std::unique_ptr<runtime::ManualClock> owned_clock_;
    runtime::ManualClock* clock_;
    PlatformDesc desc_;
    LoopClient* client_ = nullptr;
    // Copyable shared wake (issue #1852): `manual_wake()` hands a copy to a producer.
    ManualWakeHandle wake_;
    std::atomic<bool> stop_{false};
    WindowFactory window_factory_;
    MemoryClipboard clipboard_;
    ManualCompositor compositor_;
    std::array<Source, kMaxLoopSources> sources_{};
    SourceId next_source_id_ = 1;
    std::array<DisplayInfo, kMaxDisplays> displays_{};
    std::size_t display_count_ = 0;
    AppearancePreference appearance_;
    std::size_t tick_count_ = 0;

    class Events;
    std::unique_ptr<Events> events_;
};

} // namespace tessera::hal

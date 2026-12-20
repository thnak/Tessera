// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/runtime/clock.hpp"
#include "tessera/runtime/device_recovery.hpp"
#include "tessera/runtime/fixed_step.hpp"
#include "tessera/runtime/timer_queue.hpp"

#include <cstddef>
#include <cstdint>

namespace tessera::runtime {

class CompletionQueue;
class IoHealthMetrics;
class IoTaskExecutor;

struct RuntimeLoopConfig {
    FixedStepConfig fixed_step;
    bool render_on_demand = true;
    CompletionQueue* completion_queue = nullptr;
    std::size_t completion_budget = 64;
    // Optional D7 device-loss orchestration: when set, the loop polls it once per tick, never
    // presents while a recovery is required, and requests a full frame after a successful recovery.
    DeviceRecoveryController* device_recovery = nullptr;
    // Optional timer wake source (ADR-050 section 5 item 2). Borrowed, like the completion queue:
    // the composition root owns it. When set, `tick()` fires every timer due at the loop's clock
    // instant and `next_timer_wait_seconds()` tells the host how long it may park.
    TimerQueue* timers = nullptr;
};

struct RuntimeTick {
    std::uint32_t steps = 0;
    double alpha = 0.0;
    bool should_render = false;
    bool dropped_backlog = false;
    std::size_t completions = 0;
    bool completions_pending = false;
    // True while the device is lost/recovering: no frame may be presented this tick. The caller
    // must idle on the bounded platform wait (never spin) and release lost-generation resources.
    bool device_blocked = false;
    DeviceRecoveryState device_state = DeviceRecoveryState::Ready;
    // A recovery succeeded on this tick: recreate the swapchain/resources before the next render.
    bool device_recovered = false;
    // The one-shot recovery failed for this loss; stay stopped until a new loss.
    bool device_failed = false;
    // Bumps on every successful recovery; callers recreate resources when it changes.
    std::uint32_t device_generation = 0;
    // No frame is due this tick and the loop has no immediate work. Callers idle on the pacer
    // deadline / platform event wait instead of re-ticking immediately (no busy-wait). False on a
    // recovery tick: the caller recreates its resources then ticks again.
    bool idle = false;
    // True while a post-recovery full-frame repaint is pending: set on the recovery tick and on
    // the first render tick after it (the caller must paint the whole frame, damage state is
    // invalid), then cleared.
    bool full_frame = false;
    // How many timers fired inside this tick. A timer never forces a frame by itself (ADR-050
    // section 5 item 2); its callback schedules work like any other completion, so this is a
    // counter for diagnostics and tests, not a render trigger.
    std::size_t timers_fired = 0;
};

class RuntimeLoop {
public:
    explicit RuntimeLoop(Clock& clock, RuntimeLoopConfig config = {});

    RuntimeTick tick();
    void request_frame();
    void mark_render_dirty();
    void clear_render_dirty();
    void reset();

    void set_render_on_demand(bool enabled);
    void set_continuous(bool enabled);
    void set_completion_queue(CompletionQueue* queue);
    void set_completion_budget(std::size_t budget);
    // Attaches/removes the device-loss controller polled by tick() (D7).
    void set_device_recovery(DeviceRecoveryController* controller);
    // Attaches/removes the timer wake source fired by tick() (ADR-050 section 5 item 2).
    void set_timer_queue(TimerQueue* timers);
    // Publishes one I/O executor's per-lane health and cumulative counters into the diagnostics
    // registry once per tick (issue #1859, ADR-147 decision 5). Both pointers are borrowed and
    // may be null independently: a null executor or metrics object publishes nothing. Publication
    // is a bounded set of relaxed stores with no allocation, so it rides the loop's one tick
    // instead of a second timer. The device detaches the executor before its presentation stack
    // (and the pool) is released.
    void set_io_health(IoHealthMetrics* metrics, const IoTaskExecutor* executor);

    [[nodiscard]] bool should_render() const;
    [[nodiscard]] bool render_on_demand() const {
        return config_.render_on_demand;
    }
    [[nodiscard]] bool continuous() const {
        return continuous_;
    }
    [[nodiscard]] const FixedStepLoop& fixed_step() const {
        return fixed_step_;
    }
    [[nodiscard]] DeviceRecoveryController* device_recovery() const {
        return config_.device_recovery;
    }
    [[nodiscard]] TimerQueue* timer_queue() const {
        return config_.timers;
    }
    [[nodiscard]] CompletionQueue* completion_queue() const {
        return config_.completion_queue;
    }
    // Seconds the host may park before the next timer comes due, or `kNoDeadline` when nothing is
    // scheduled (or no queue is attached). Never negative: a due timer asks for 0, so a host that
    // clamps its platform wait to the minimum of this and the pacer's deadline cannot oversleep a
    // timer. This is the join ADR-050 section 5 item 2 specifies, and it is a pure query: calling
    // it neither fires a timer nor advances time.
    [[nodiscard]] double next_timer_wait_seconds() const;
    // The loop's clock instant, so a caller can turn "in N seconds" into the absolute deadline a
    // `TimerQueue` takes without owning a second reference to the clock.
    [[nodiscard]] double now_seconds() const {
        return clock_->now_seconds();
    }
    // The clock itself, for a caller that brackets its own stages around the loop's ticks (the
    // host's production stage timers, Phase 1) instead of copying the loop's instant math.
    [[nodiscard]] Clock* stage_clock() const noexcept {
        return clock_;
    }

private:
    Clock* clock_ = nullptr;
    RuntimeLoopConfig config_;
    FixedStepLoop fixed_step_;
    // Borrowed I/O-health publication pair (issue #1859); either may be null.
    IoHealthMetrics* io_health_ = nullptr;
    const IoTaskExecutor* io_executor_ = nullptr;
    double last_time_ = 0.0;
    bool started_ = false;
    bool continuous_ = false;
    bool render_dirty_ = false;
    bool frame_requested_ = false;
    bool full_frame_pending_ = false;
};

} // namespace tessera::runtime

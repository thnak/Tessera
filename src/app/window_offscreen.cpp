// SPDX-License-Identifier: MIT
//
// The window driver's half of the offscreen layer pool (docs/design/gpu/offscreen-layers.md section
// 5e): it samples the pool after every frame, so a cap that makes a layer, mask, filter or glass
// node paint without its effect is a counter and one logged warning instead of a silent difference,
// and it frees the pool's idle targets when the scene has settled, so a static UI holds no layer
// memory.

#include "tessera/diagnostics/offscreen_pressure.hpp"
#include "tessera/hal/timer/steady_time.hpp"
#include "window_image.hpp"
#include "window_impl.hpp"
#include "window_vector.hpp"
#include "window_view_transition.hpp"

#include <algorithm>

namespace tessera::app {

namespace hal = tessera::hal;

void WindowHost::Impl::init_offscreen_diagnostics() {
    own_logger.add_sink(stderr_sink);
    diagnostics::Logger* const logger = options.logger != nullptr ? options.logger : &own_logger;
    offscreen_pressure = diagnostics::OffscreenPressureReporter(logger, options.metrics);
    // The frame-budget recorder (Phase 1): registers its three gauges/counter on the app's own
    // registry when one was supplied, so `frame.time_us` has a production producer instead of
    // existing only in a GPU test. The registry is borrowed and outlives this host, exactly like
    // the offscreen reporter's metrics pointer above; no registry means no recorder.
    if (options.metrics != nullptr) {
        frame_budget.emplace(*options.metrics, options.runtime.frame_budget_ms);
    }
}

void WindowHost::Impl::observe_offscreen() {
    rendering::gpu::Batched2DRenderer* const batched = renderer();
    if (batched == nullptr) {
        return;
    }
    const rendering::gpu::OffscreenPoolStats pool = batched->offscreen_stats();
    stats.offscreen_peak_live = std::max(stats.offscreen_peak_live, pool.peak_live_max);
    stats.offscreen_bytes = pool.bytes;
    stats.offscreen_refused = pool.exhausted_total;
    if (pool.peak_live > 0) {
        offscreen_last_use_seconds = hal::steady_now_seconds();
    }
    diagnostics::OffscreenPressure pressure;
    pressure.targets = pool.targets;
    pressure.peak_live = pool.peak_live;
    pressure.max_targets = pool.max_targets;
    pressure.bytes = pool.bytes;
    pressure.max_bytes = pool.max_bytes;
    pressure.exhausted = pool.exhausted;
    pressure.exhausted_total = pool.exhausted_total;
    (void)offscreen_pressure.observe(pressure, stats.frames);
}

std::uint32_t WindowHost::Impl::incomplete_frames() const noexcept {
    std::uint32_t count = 0;
    if (group == nullptr) {
        return count;
    }
    for (const WindowHost* const window : group->windows()) {
        for (const auto& commands : window->impl_->in_flight) {
            count += commands != nullptr && !commands->is_complete() ? 1U : 0U;
        }
    }
    return count;
}

void WindowHost::Impl::trim_idle_offscreen(double now_seconds) {
    if (view_transition != nullptr) {
        view_transition->trim();
    }
    // The pools are shared by the windows of a group, so only a lone window may empty them.
    const bool sole = group != nullptr && group->window_count() == 1;
    const bool pressed = memory_pressure_pending;
    // Evicted image textures the last frames parked: a settled scene holds none.
    if (detail::ImageStack* const images = sole ? group->image() : nullptr; images != nullptr) {
        bool idle = true;
        for (const auto& commands : in_flight) {
            idle = idle && (commands == nullptr || commands->is_complete());
        }
        if (idle) {
            images->release_retired();
        }
    }
    // The same for vector textures; every window's frames are looked at, so a group does too.
    if (detail::VectorStack* const vectors = vector();
        vectors != nullptr && incomplete_frames() == 0U) {
        vectors->release_retired();
    }
    rendering::gpu::Batched2DRenderer* const batched = renderer();
    const bool offscreen_due = sole && batched != nullptr && stats.offscreen_bytes != 0 &&
                               (pressed || now_seconds - offscreen_last_use_seconds >=
                                               options.runtime.offscreen_idle_seconds);
    if (!offscreen_due && !pressed) {
        return;
    }
    // A non-blocking look at the frames this window has in flight: the GPU must be done with every
    // pooled target and texture before it is destroyed. A pressure hint waits for them.
    for (const auto& commands : in_flight) {
        if (commands != nullptr && !commands->is_complete()) {
            return;
        }
    }
    if (offscreen_due) {
        batched->trim_offscreen_targets(true);
        stats.offscreen_bytes = batched->offscreen_stats().bytes;
    }
    if (!pressed) {
        return;
    }
    // Only what rebuilds without a visible change: textures upload again from the decoded pixels.
    // The heap goes last, so it returns what the releases above freed.
    memory_pressure_pending = false;
    if (detail::ImageStack* const images = sole ? group->image() : nullptr; images != nullptr) {
        images->release_textures();
    }
    heap_trim_policy.trimmed(runtime::heap_trim(), now_seconds);
    ++stats.memory_pressure_trims;
}

void WindowHost::Impl::trim_idle_heap(double now_seconds) {
    if (!heap_trim_policy.should_sample(now_seconds)) {
        return;
    }
    const std::optional<runtime::HeapSample> before = runtime::heap_sample();
    if (!before.has_value() || !heap_trim_policy.should_trim(*before, now_seconds)) {
        return;
    }
    heap_trim_policy.trimmed(runtime::heap_trim(), now_seconds);
}

} // namespace tessera::app

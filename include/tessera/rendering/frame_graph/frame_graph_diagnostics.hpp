// SPDX-License-Identifier: MIT
//
// Frame-graph diagnostics (ADR-146 landing 6, issue #1854): the counters a compiled plan and its
// execution expose, published through the existing diagnostics metrics registry
// (docs/design/diagnostics.md section 5). Registration happens once; recording a frame is a
// handful of relaxed atomic adds, so nothing here allocates or blocks on a frame path.

#pragma once

#include "tessera/rendering/frame_graph/frame_graph_executor.hpp"

#include <cstddef>
#include <cstdint>
#include <span>

namespace tessera::diagnostics {
class MetricsRegistry;
} // namespace tessera::diagnostics

namespace tessera::rendering::frame_graph {

// A frame that presented only OS-compositor layers (ADR-146 section 4, landing 5 follow-up): no
// frame graph was compiled and no UI target was acquired, painted or presented. It is recorded in
// the same per-frame configuration sample as a compiled plan, so "what did this frame choose" has
// one source of truth. The bit does not collide with the planner's configuration bits (0-8).
inline constexpr std::uint32_t kFrameConfigurationLayerOnly = 1U << 9;

// The per-frame sample (last values), beside the cumulative counters below. A reader that wants
// "what did this frame choose" reads this; a reader that wants rates reads the cumulative counters
// or the registry.
struct FrameGraphFrameSample {
    std::uint32_t configuration = 0;
    std::uint32_t passes = 0;
    std::uint32_t culled = 0;
    std::uint32_t transitions = 0;
    std::uint32_t transition_batches = 0;
    std::uint32_t transients_created = 0;
    std::uint32_t transients_reused = 0;
    std::uint32_t transients_aliased = 0;
    bool plan_cache_hit = false;
    bool underlay_hook = false;
    bool overlay_hook = false;
    std::uint32_t gpu_pass_samples = 0;
    std::uint32_t gpu_pass_unavailable = 0;
};

// Cumulative graph accounting. Zero until record_plan()/record_execution() is called, which is the
// "the graph is not used" contract: constructing this type alone registers names at zero.
struct FrameGraphCounters {
    std::uint64_t passes_executed = 0;
    std::uint64_t passes_culled = 0;
    std::uint64_t transitions = 0;
    std::uint64_t transition_batches = 0;
    std::uint64_t transients_created = 0;
    std::uint64_t transients_reused = 0;
    std::uint64_t transients_aliased = 0;
    std::uint64_t plan_cache_hits = 0;
    std::uint64_t plan_cache_misses = 0;
    std::uint64_t pass_cpu_ns = 0;
    std::uint64_t gpu_pass_samples = 0;
    std::uint64_t gpu_pass_unavailable = 0;
    // Last chosen configuration bits and hook presence (gauges in the registry).
    std::uint32_t configuration = 0;
    bool underlay_hook = false;
    bool overlay_hook = false;
};

// Stable registry names (docs/design/diagnostics.md section 5.1):
//   gpu.frame_graph.passes_executed      counter
//   gpu.frame_graph.passes_culled        counter
//   gpu.frame_graph.transitions          counter
//   gpu.frame_graph.transition_batches   counter
//   gpu.frame_graph.transients_created   counter
//   gpu.frame_graph.transients_reused    counter
//   gpu.frame_graph.transients_aliased   counter
//   gpu.frame_graph.plan_cache_hits      counter
//   gpu.frame_graph.plan_cache_misses    counter
//   gpu.frame_graph.pass_cpu_ns          counter (nanoseconds)
//   gpu.frame_graph.gpu_pass_samples     counter
//   gpu.frame_graph.gpu_pass_unavailable counter
//   gpu.frame_graph.configuration        gauge
//   gpu.frame_graph.underlay_hook        gauge (0/1)
//   gpu.frame_graph.overlay_hook         gauge (0/1)
class FrameGraphDiagnostics {
public:
    FrameGraphDiagnostics() = default;
    explicit FrameGraphDiagnostics(tessera::diagnostics::MetricsRegistry* metrics) {
        bind(metrics);
    }

    // Registers the stable names once. A null registry, or a second call, changes nothing; every
    // later record then keeps the internal counters without publishing.
    void bind(tessera::diagnostics::MetricsRegistry* metrics) noexcept;

    // After a plan was selected: `cache_hit` true when the plan cache returned the previous plan.
    // Culled passes and transient counts are plan facts, so a hit counts them as reused/covered
    // again; a miss counts the newly compiled transients as created.
    void record_plan(bool cache_hit, const CompiledFrameGraph& plan, std::uint32_t configuration,
                     bool underlay_hook, bool overlay_hook) noexcept;

    // After a frame presented only OS-compositor layers: records `kFrameConfigurationLayerOnly` in
    // the same per-frame configuration sample a compiled plan reports, with zero passes, no cache
    // movement and no execution counters. The plan itself was not involved.
    void record_layer_only() noexcept;

    // After record_frame_graph() ran: executed passes, abstract transitions and the batches that
    // carried them.
    void record_execution(const FrameGraphExecutionStats& stats) noexcept;

    // After a plan was recorded: the per-pass CPU timings, summed into `pass_cpu_ns`.
    void record_pass_timings(std::span<const FrameGraphPassTiming> timings) noexcept;

    // Per-pass GPU timestamp pairs read after a submission completed: `samples` intervals were
    // readable, `unavailable` passes had no usable pair (a device without timestamps, a grouped
    // pass, or a frame whose pair was unusable). CPU timings are unaffected either way.
    void record_gpu_samples(std::uint32_t samples, std::uint32_t unavailable) noexcept;

    [[nodiscard]] const FrameGraphCounters& counters() const noexcept {
        return counters_;
    }
    [[nodiscard]] const FrameGraphFrameSample& last_frame() const noexcept {
        return last_frame_;
    }
    [[nodiscard]] bool bound() const noexcept {
        return metrics_ != nullptr;
    }

private:
    struct Ids {
        std::size_t passes_executed = 0;
        std::size_t passes_culled = 0;
        std::size_t transitions = 0;
        std::size_t transition_batches = 0;
        std::size_t transients_created = 0;
        std::size_t transients_reused = 0;
        std::size_t transients_aliased = 0;
        std::size_t plan_cache_hits = 0;
        std::size_t plan_cache_misses = 0;
        std::size_t pass_cpu_ns = 0;
        std::size_t gpu_pass_samples = 0;
        std::size_t gpu_pass_unavailable = 0;
        std::size_t configuration = 0;
        std::size_t underlay_hook = 0;
        std::size_t overlay_hook = 0;
    };

    tessera::diagnostics::MetricsRegistry* metrics_ = nullptr;
    Ids ids_{};
    FrameGraphCounters counters_{};
    FrameGraphFrameSample last_frame_{};
};

} // namespace tessera::rendering::frame_graph

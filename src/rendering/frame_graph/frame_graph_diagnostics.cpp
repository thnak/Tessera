// SPDX-License-Identifier: MIT
//
// Frame-graph diagnostics accounting (ADR-146 landing 6, issue #1854). Registration allocates the
// registry slot names once; every record path is a handful of relaxed adds, so it stays off the
// allocation/blocking rules for a frame path.

#include "tessera/diagnostics/metrics.hpp"
#include "tessera/rendering/frame_graph/frame_graph_diagnostics.hpp"

#include <cmath>

namespace tessera::rendering::frame_graph {

void FrameGraphDiagnostics::bind(tessera::diagnostics::MetricsRegistry* metrics) noexcept {
    if (metrics == nullptr || metrics_ != nullptr) {
        return;
    }
    metrics_ = metrics;
    ids_.passes_executed = metrics_->add_counter("gpu.frame_graph.passes_executed");
    ids_.passes_culled = metrics_->add_counter("gpu.frame_graph.passes_culled");
    ids_.transitions = metrics_->add_counter("gpu.frame_graph.transitions");
    ids_.transition_batches = metrics_->add_counter("gpu.frame_graph.transition_batches");
    ids_.transients_created = metrics_->add_counter("gpu.frame_graph.transients_created");
    ids_.transients_reused = metrics_->add_counter("gpu.frame_graph.transients_reused");
    ids_.transients_aliased = metrics_->add_counter("gpu.frame_graph.transients_aliased");
    ids_.plan_cache_hits = metrics_->add_counter("gpu.frame_graph.plan_cache_hits");
    ids_.plan_cache_misses = metrics_->add_counter("gpu.frame_graph.plan_cache_misses");
    ids_.pass_cpu_ns = metrics_->add_counter("gpu.frame_graph.pass_cpu_ns");
    ids_.gpu_pass_samples = metrics_->add_counter("gpu.frame_graph.gpu_pass_samples");
    ids_.gpu_pass_unavailable = metrics_->add_counter("gpu.frame_graph.gpu_pass_unavailable");
    ids_.configuration = metrics_->add_gauge("gpu.frame_graph.configuration");
    ids_.underlay_hook = metrics_->add_gauge("gpu.frame_graph.underlay_hook");
    ids_.overlay_hook = metrics_->add_gauge("gpu.frame_graph.overlay_hook");
}

void FrameGraphDiagnostics::record_plan(bool cache_hit, const CompiledFrameGraph& plan,
                                        std::uint32_t configuration, bool underlay_hook,
                                        bool overlay_hook) noexcept {
    std::uint32_t aliased = 0;
    for (const TransientAllocation& transient : plan.transients()) {
        if (transient.alias_group != kInvalidFrameGraphIndex) {
            ++aliased;
        }
    }
    const std::uint32_t transient_count = static_cast<std::uint32_t>(plan.transients().size());
    const std::uint32_t culled = static_cast<std::uint32_t>(plan.culled().size());

    FrameGraphFrameSample& frame = last_frame_;
    frame.configuration = configuration;
    frame.culled = culled;
    frame.transients_created = cache_hit ? 0U : transient_count;
    frame.transients_reused = cache_hit ? transient_count : 0U;
    frame.transients_aliased = aliased;
    frame.plan_cache_hit = cache_hit;
    frame.underlay_hook = underlay_hook;
    frame.overlay_hook = overlay_hook;

    counters_.configuration = configuration;
    counters_.underlay_hook = underlay_hook;
    counters_.overlay_hook = overlay_hook;
    counters_.passes_culled += culled;
    counters_.transients_aliased += aliased;
    if (cache_hit) {
        ++counters_.plan_cache_hits;
        counters_.transients_reused += transient_count;
    } else {
        ++counters_.plan_cache_misses;
        counters_.transients_created += transient_count;
    }

    if (metrics_ == nullptr) {
        return;
    }
    if (cache_hit) {
        metrics_->increment(ids_.plan_cache_hits);
        metrics_->increment(ids_.transients_reused, transient_count);
    } else {
        metrics_->increment(ids_.plan_cache_misses);
        metrics_->increment(ids_.transients_created, transient_count);
    }
    metrics_->increment(ids_.passes_culled, culled);
    metrics_->increment(ids_.transients_aliased, aliased);
    metrics_->set(ids_.configuration, configuration);
    metrics_->set(ids_.underlay_hook, underlay_hook ? 1U : 0U);
    metrics_->set(ids_.overlay_hook, overlay_hook ? 1U : 0U);
}

void FrameGraphDiagnostics::record_layer_only() noexcept {
    // A fresh sample: passes, culled passes, transitions, transients and the hook gauges describe a
    // compiled plan, and this frame had none. The cumulative plan-cache counters do not move.
    last_frame_ = FrameGraphFrameSample{};
    last_frame_.configuration = kFrameConfigurationLayerOnly;
    counters_.configuration = kFrameConfigurationLayerOnly;
    counters_.underlay_hook = false;
    counters_.overlay_hook = false;
    if (metrics_ != nullptr) {
        metrics_->set(ids_.configuration, kFrameConfigurationLayerOnly);
        metrics_->set(ids_.underlay_hook, 0);
        metrics_->set(ids_.overlay_hook, 0);
    }
}

void FrameGraphDiagnostics::record_execution(const FrameGraphExecutionStats& stats) noexcept {
    last_frame_.passes = stats.executed_passes;
    last_frame_.transitions = stats.transitions;
    last_frame_.transition_batches = stats.transition_batches;

    counters_.passes_executed += stats.executed_passes;
    counters_.transitions += stats.transitions;
    counters_.transition_batches += stats.transition_batches;

    if (metrics_ == nullptr) {
        return;
    }
    metrics_->increment(ids_.passes_executed, stats.executed_passes);
    metrics_->increment(ids_.transitions, stats.transitions);
    metrics_->increment(ids_.transition_batches, stats.transition_batches);
}

void FrameGraphDiagnostics::record_pass_timings(
    std::span<const FrameGraphPassTiming> timings) noexcept {
    double milliseconds = 0.0;
    for (const FrameGraphPassTiming& timing : timings) {
        milliseconds += timing.cpu_ms;
    }
    if (!std::isfinite(milliseconds) || milliseconds <= 0.0) {
        return;
    }
    const auto nanoseconds = static_cast<std::uint64_t>(std::llround(milliseconds * 1'000'000.0));
    counters_.pass_cpu_ns += nanoseconds;
    if (metrics_ != nullptr) {
        metrics_->increment(ids_.pass_cpu_ns, nanoseconds);
    }
}

void FrameGraphDiagnostics::record_gpu_samples(std::uint32_t samples,
                                               std::uint32_t unavailable) noexcept {
    last_frame_.gpu_pass_samples = samples;
    last_frame_.gpu_pass_unavailable = unavailable;
    counters_.gpu_pass_samples += samples;
    counters_.gpu_pass_unavailable += unavailable;
    if (metrics_ != nullptr) {
        metrics_->increment(ids_.gpu_pass_samples, samples);
        metrics_->increment(ids_.gpu_pass_unavailable, unavailable);
    }
}

} // namespace tessera::rendering::frame_graph

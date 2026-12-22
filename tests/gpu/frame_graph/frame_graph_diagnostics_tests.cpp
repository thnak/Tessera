// SPDX-License-Identifier: MIT
//
// Frame-graph diagnostics (ADR-146 landing 6, issue #1854) on the null backend: the counter values
// for a known graph (live/culled passes, transitions and batches, transient pool and aliasing),
// plan-cache hit/miss accounting, the per-pass CPU timing array, the trace marker order, the
// unavailable-timestamp accounting for a device without timestamps, and the zero accounting of a
// diagnostics object no graph used.

#include "tessera/diagnostics/metrics.hpp"
#include "tessera/diagnostics/trace.hpp"
#include "tessera/rendering/frame_graph/compiled_frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph_diagnostics.hpp"
#include "tessera/rendering/frame_graph/frame_graph_executor.hpp"
#include "tessera/rendering/frame_graph/frame_graph_plan_cache.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>
#include <string_view>
#include <vector>

namespace {

namespace diag = tessera::diagnostics;
namespace fg = tessera::rendering::frame_graph;
namespace rhi = tessera::rendering::rhi;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "frame_graph_diagnostics: " << message << "\n";
    }
    return condition;
}

fg::FrameGraphLimits limits() {
    return fg::FrameGraphLimits{8, 8, 32, 8, 32, 32};
}

fg::ResourceDesc target_desc() {
    fg::ResourceDesc desc;
    desc.kind = fg::ResourceKind::RenderTarget;
    desc.lifetime = fg::ResourceLifetime::Transient;
    desc.extent = {8, 8};
    desc.final_state = fg::ResourceState::TransferSrc;
    return desc;
}

struct Probe {
    std::uint32_t marker = 0;
};

void record_probe(void* user, const fg::FrameGraphPassContext&) {
    ++static_cast<Probe*>(user)->marker;
    // Outlast one clock tick: four empty passes can all measure 0 ns where the steady clock
    // ticks every 100 ns (Windows), and the accumulated-timing check would fail.
    const auto entered = std::chrono::steady_clock::now();
    while (std::chrono::steady_clock::now() == entered) {
    }
}

std::size_t id_of(const diag::MetricsRegistry& metrics, std::string_view name) {
    for (std::size_t id = 0; id < metrics.size(); ++id) {
        if (metrics.name(id) == name) {
            return id;
        }
    }
    return diag::MetricsRegistry::kInvalidMetric;
}

std::uint64_t value_of(const diag::MetricsRegistry& metrics, std::string_view name) {
    return metrics.value(id_of(metrics, name));
}

// A known four-live-pass graph plus one culled pass. Two transient targets have disjoint lifetimes
// (pass 0 and pass 2..3) and the same descriptor, so with the aliasing capability they share one
// storage group.
struct Fixture {
    fg::FrameGraph graph{limits()};
    fg::CompiledFrameGraph unused_plan{limits()};
    fg::ResourceId target_a{};
    fg::ResourceId target_b{};
    fg::ResourceId dead{};
    Probe probes[4]{};

    bool build() {
        target_a = *graph.add_resource(target_desc());
        target_b = *graph.add_resource(target_desc());
        dead = *graph.add_resource(target_desc());

        const fg::ResourceAccess a_write[]{
            fg::ResourceAccess{target_a, fg::ResourceState::ColorAttachment}};
        fg::PassDesc p0;
        p0.name = "underlay";
        p0.side_effect = true;
        p0.writes = a_write;
        p0.record = &record_probe;
        p0.user = &probes[0];
        const auto p0_id = graph.add_pass(p0);

        // A side-effecting root between the two transient lifetimes, so they do not overlap.
        fg::PassDesc p1;
        p1.name = "paint";
        p1.side_effect = true;
        p1.record = &record_probe;
        p1.user = &probes[1];
        const auto p1_id = graph.add_pass(p1);

        const fg::ResourceAccess b_write[]{
            fg::ResourceAccess{target_b, fg::ResourceState::ColorAttachment}};
        fg::PassDesc p2;
        p2.name = "overlay";
        p2.side_effect = true;
        p2.writes = b_write;
        p2.record = &record_probe;
        p2.user = &probes[2];
        const auto p2_id = graph.add_pass(p2);

        const fg::ResourceAccess b_read[]{
            fg::ResourceAccess{target_b, fg::ResourceState::ShaderRead}};
        fg::PassDesc p3;
        p3.name = "compose";
        p3.side_effect = true;
        p3.reads = b_read;
        p3.record = &record_probe;
        p3.user = &probes[3];
        const auto p3_id = graph.add_pass(p3);

        const fg::ResourceAccess dead_write[]{
            fg::ResourceAccess{dead, fg::ResourceState::ColorAttachment}};
        fg::PassDesc p4;
        p4.name = "culled";
        p4.side_effect = false;
        p4.writes = dead_write;
        p4.record = &record_probe;
        const auto p4_id = graph.add_pass(p4);

        return p0_id.has_value() && p1_id.has_value() && p2_id.has_value() && p3_id.has_value() &&
               p4_id.has_value();
    }
};

bool test_counters_and_trace() {
    bool ok = true;
    diag::MetricsRegistry metrics;
    fg::FrameGraphDiagnostics diagnostics(&metrics);
    Fixture fixture;
    ok = expect(fixture.build(), "the diagnostics graph is declared") && ok;

    fg::CompileDesc desc;
    desc.key.extent = {8, 8};
    desc.key.target_extent = {8, 8};
    desc.key.capabilities = fg::kCapabilityMemoryAliasing;
    fg::FrameGraphPlanCache cache(limits());
    const auto first = cache.get(fixture.graph, desc);
    ok = expect(first.has_value() && cache.last_hit() == false,
                "the first get compiles a plan (a miss)") &&
         ok;
    if (!first) {
        return false;
    }
    const fg::CompiledFrameGraph& plan = **first;
    ok = expect(!plan.culled().empty() && plan.passes().size() == 4,
                "the dead pass is culled and four passes are live") &&
         ok;
    ok = expect(plan.transients().size() == 2, "two live transient targets are planned") && ok;
    std::uint32_t aliased = 0;
    for (const fg::TransientAllocation& transient : plan.transients()) {
        aliased += transient.alias_group != fg::kInvalidFrameGraphIndex ? 1U : 0U;
    }
    ok = expect(aliased == 2, "disjoint equal transients share one aliasing group") && ok;
    diagnostics.record_plan(cache.last_hit(), plan, desc.key.configuration, true, false);

    const auto second = cache.get(fixture.graph, desc);
    ok =
        expect(second.has_value() && cache.last_hit(), "the second identical get hits the cache") &&
        ok;
    diagnostics.record_plan(cache.last_hit(), **second, desc.key.configuration, true, false);

    // Record with diagnostics: per-pass CPU timings, counters, and the trace marker order.
    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    auto target_a = device->create_render_target(rhi::RenderTargetDesc{{8, 8}});
    auto target_b = device->create_render_target(rhi::RenderTargetDesc{{8, 8}});
    auto dead_target = device->create_render_target(rhi::RenderTargetDesc{{8, 8}});
    std::array<fg::FrameGraphResourceBinding, 8> bindings{};
    bindings[fixture.target_a.index].target = target_a.get();
    bindings[fixture.target_b.index].target = target_b.get();
    bindings[fixture.dead.index].target = dead_target.get();
    std::vector<rhi::ResourceStateTransition> scratch(limits().max_transitions);
    auto commands = device->create_command_list();

    diag::TraceRecorder recorder;
    recorder.start();
    std::array<fg::FrameGraphPassTiming, 8> timings{};
    fg::FrameGraphExecutionStats execution;
    fg::FrameGraphRecordDiagnostics record_diagnostics;
    record_diagnostics.trace = &recorder;
    record_diagnostics.frame = 7;
    record_diagnostics.pass_timings = timings;
    record_diagnostics.stats = &execution;
    ok = expect(fg::record_frame_graph(plan, *commands,
                                       std::span<const fg::FrameGraphResourceBinding>{
                                           bindings.data(), plan.resource_count()},
                                       scratch, &record_diagnostics),
                "the plan records with diagnostics") &&
         ok;
    diagnostics.record_execution(execution);
    diagnostics.record_pass_timings(
        std::span<const fg::FrameGraphPassTiming>{timings.data(), plan.passes().size()});

    // The executed counters match the plan exactly; computing the expectation from the plan keeps
    // the assertion meaningful without duplicating the derivation rules here.
    std::uint32_t expected_transitions =
        static_cast<std::uint32_t>(plan.terminal_transitions().size());
    std::uint32_t expected_batches = plan.terminal_transitions().empty() ? 0U : 1U;
    for (const fg::CompiledPass& pass : plan.passes()) {
        if (!plan.transitions(pass).empty()) {
            expected_transitions += static_cast<std::uint32_t>(plan.transitions(pass).size());
            ++expected_batches;
        }
    }
    ok = expect(execution.executed_passes == 4 && execution.transitions == expected_transitions &&
                    execution.transition_batches == expected_batches,
                "executed passes, transitions and batches match the compiled plan") &&
         ok;
    ok = expect(value_of(metrics, "gpu.frame_graph.passes_executed") == 4,
                "the executed-pass counter is published") &&
         ok;
    ok = expect(value_of(metrics, "gpu.frame_graph.passes_culled") == 2,
                "each plan selection counts its culled pass") &&
         ok;
    ok = expect(value_of(metrics, "gpu.frame_graph.transitions") == expected_transitions &&
                    value_of(metrics, "gpu.frame_graph.transition_batches") == expected_batches,
                "transition counters are published") &&
         ok;
    ok = expect(value_of(metrics, "gpu.frame_graph.plan_cache_hits") == 1 &&
                    value_of(metrics, "gpu.frame_graph.plan_cache_misses") == 1,
                "plan-cache hit/miss counters are published") &&
         ok;
    ok = expect(diagnostics.counters().transients_created == 2 &&
                    diagnostics.counters().transients_reused == 2 &&
                    diagnostics.counters().transients_aliased == 4,
                "the plan's transients are created once, reused on the hit, aliased twice") &&
         ok;
    ok = expect(diagnostics.counters().pass_cpu_ns > 0,
                "the per-pass CPU timings are accumulated") &&
         ok;
    ok =
        expect(diagnostics.last_frame().configuration == 0 &&
                   diagnostics.last_frame().culled == 1 && diagnostics.last_frame().passes == 4 &&
                   diagnostics.last_frame().underlay_hook && !diagnostics.last_frame().overlay_hook,
               "the last-frame sample carries configuration, passes, culled and hooks") &&
        ok;
    ok = expect(value_of(metrics, "gpu.frame_graph.underlay_hook") == 1 &&
                    value_of(metrics, "gpu.frame_graph.overlay_hook") == 0 &&
                    value_of(metrics, "gpu.frame_graph.configuration") == 0,
                "configuration and hook gauges are published") &&
         ok;

    ok = expect(timings[0].name == "underlay" && timings[1].name == "paint" &&
                    timings[2].name == "overlay" && timings[3].name == "compose",
                "the timing array is in compiled pass order") &&
         ok;
    ok = expect(fixture.probes[0].marker == 1 && fixture.probes[1].marker == 1 &&
                    fixture.probes[2].marker == 1 && fixture.probes[3].marker == 1,
                "every live callback ran once") &&
         ok;

#if defined(TESSERA_ENABLE_TRACING)
    const auto events = recorder.events();
    ok = expect(events.size() == 4, "one trace marker per live pass") && ok;
    if (events.size() == 4) {
        ok = expect(events[0].name == "underlay" && events[0].phase == diag::TracePhase::Instant &&
                        events[1].name == "paint" && events[2].name == "overlay" &&
                        events[3].name == "compose",
                    "the trace markers are Instant events in compiled pass order") &&
             ok;
        ok = expect(events[0].frame == 7 && events[0].track == diag::TraceTrack::Cpu,
                    "each marker carries the frame and the CPU track") &&
             ok;
    }
#endif

    // The null device has no timestamp capability: the frame keeps its CPU timings and counts every
    // pass as an unavailable GPU sample.
    auto null_commands = device->create_command_list();
    ok = expect(!null_commands->begin_gpu_pass_timestamps(0, execution.executed_passes),
                "the null backend reports no per-pass timestamps") &&
         ok;
    diagnostics.record_gpu_samples(0, execution.executed_passes);
    ok = expect(diagnostics.last_frame().gpu_pass_samples == 0 &&
                    diagnostics.last_frame().gpu_pass_unavailable == 4,
                "an unusable timestamp frame counts one unavailable sample per pass") &&
         ok;
    ok = expect(value_of(metrics, "gpu.frame_graph.gpu_pass_unavailable") == 4,
                "the unavailable-sample counter is published") &&
         ok;
    return ok;
}

bool test_zero_accounting() {
    bool ok = true;
    diag::MetricsRegistry metrics;
    fg::FrameGraphDiagnostics unused(&metrics);
    const fg::FrameGraphCounters& counters = unused.counters();
    ok = expect(counters.passes_executed == 0 && counters.passes_culled == 0 &&
                    counters.transitions == 0 && counters.transition_batches == 0 &&
                    counters.transients_created == 0 && counters.transients_reused == 0 &&
                    counters.transients_aliased == 0 && counters.plan_cache_hits == 0 &&
                    counters.plan_cache_misses == 0 && counters.pass_cpu_ns == 0 &&
                    counters.gpu_pass_samples == 0 && counters.gpu_pass_unavailable == 0,
                "an unused diagnostics object keeps every counter at zero") &&
         ok;
    for (std::size_t id = 0; id < metrics.size(); ++id) {
        ok = expect(metrics.value(id) == 0, "a freshly bound registry reports zero") && ok;
    }
    ok = expect(metrics.size() == 15, "the fifteen stable graph metrics are registered") && ok;
    return ok;
}

} // namespace

int main() {
    const bool ok = test_counters_and_trace() && test_zero_accounting();
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "frame_graph_diagnostics: ok\n";
    return 0;
}

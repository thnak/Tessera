// SPDX-License-Identifier: MIT
//
// Per-pass GPU timestamps on Vulkan/lavapipe (ADR-146 landing 6, issue #1854). A two-pass graph is
// recorded with the executor's diagnostics enabled; the command list arms both the frame pair and
// the per-pass ring, submits, and the completed intervals are read without waiting. Skipped when
// the device has no usable timestamp queries; on lavapipe every pass must produce a nonzero
// interval, which is what proves the timing path works above the RHI.

#include "tessera/diagnostics/trace.hpp"
#include "tessera/rendering/frame_graph/compiled_frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph_executor.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/vulkan/vulkan_device.hpp"
#include "tessera/rendering/vulkan/vulkan_validation.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <memory>
#include <span>
#include <vector>

namespace {

namespace fg = tessera::rendering::frame_graph;
namespace rhi = tessera::rendering::rhi;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "frame_graph_diagnostics_vulkan: " << message << "\n";
    }
    return condition;
}

void record_clear(void* user, const fg::FrameGraphPassContext& context) {
    auto* target = static_cast<rhi::RenderTarget*>(user);
    rhi::RenderTargetDesc desc;
    desc.extent = target->extent();
    desc.format = target->format();
    desc.sample_count = target->sample_count();
    context.commands->begin_render_pass(*target, desc);
    context.commands->end_render_pass();
}

void record_noop(void*, const fg::FrameGraphPassContext&) {}

} // namespace

int main() {
    rhi::DeviceDesc desc;
    desc.backend = rhi::Backend::Vulkan;
    desc.validation = true;

    std::unique_ptr<rhi::Device> device;
    try {
        device = tessera::rendering::vulkan::create_vulkan_device(desc);
    } catch (const std::exception& error) {
        tessera::testing::out() << "frame_graph_diagnostics_vulkan: skipped (Vulkan device "
                                   "unavailable: "
                                << error.what() << ")\n";
        return 0;
    }
    const rhi::GpuTimestampCapability capability = device->timestamp_capability();
    if (!capability.usable()) {
        tessera::testing::out() << "frame_graph_diagnostics_vulkan: skipped (no usable GPU "
                                   "timestamps)\n";
        return 0;
    }
    tessera::rendering::vulkan::reset_validation_message_count();
    bool ok = true;
    constexpr std::uint32_t kExtent = 8;
    auto target = device->create_render_target(rhi::RenderTargetDesc{{kExtent, kExtent}});

    const fg::FrameGraphLimits limits{4, 4, 16, 4, 16, 16};
    fg::FrameGraph graph(limits);
    fg::ResourceDesc target_desc;
    target_desc.kind = fg::ResourceKind::RenderTarget;
    target_desc.lifetime = fg::ResourceLifetime::Transient;
    target_desc.extent = {kExtent, kExtent};
    target_desc.final_state = fg::ResourceState::TransferSrc;
    const fg::ResourceId graph_target = *graph.add_resource(target_desc);

    fg::ResourceAccess write_access[]{
        fg::ResourceAccess{graph_target, fg::ResourceState::ColorAttachment}};
    fg::PassDesc clear;
    clear.kind = fg::PassKind::Graphics;
    clear.self_managed = true;
    clear.side_effect = true;
    clear.name = "clear";
    clear.writes = write_access;
    clear.record = &record_clear;
    clear.user = target.get();
    const auto added_clear = graph.add_pass(clear);

    fg::ResourceAccess read_access[]{
        fg::ResourceAccess{graph_target, fg::ResourceState::ShaderRead}};
    fg::PassDesc verify;
    verify.kind = fg::PassKind::Graphics;
    verify.self_managed = true;
    verify.side_effect = true;
    verify.name = "verify";
    verify.reads = read_access;
    verify.record = &record_noop;
    const auto added_verify = graph.add_pass(verify);
    ok = expect(added_clear.has_value() && added_verify.has_value(),
                "the timestamp graph is declared") &&
         ok;

    fg::CompiledFrameGraph plan(limits);
    ok = expect(plan.compile(graph, fg::CompileDesc{}).has_value() && plan.valid(),
                "the timestamp graph compiles") &&
         ok;
    if (!ok) {
        return 1;
    }

    auto commands = device->create_command_list();
    ok = expect(commands->begin_gpu_timestamps(0), "the frame timestamp pair arms") && ok;
    ok = expect(commands->begin_gpu_pass_timestamps(0, 2), "the per-pass ring arms") && ok;

    std::array<fg::FrameGraphResourceBinding, 4> bindings{};
    bindings[graph_target.index].target = target.get();
    std::vector<rhi::ResourceStateTransition> scratch(limits.max_transitions);
    std::array<fg::FrameGraphPassTiming, 4> timings{};
    fg::FrameGraphExecutionStats execution;
    fg::FrameGraphRecordDiagnostics diagnostics;
    diagnostics.frame = 3;
    diagnostics.pass_timings = timings;
    diagnostics.stats = &execution;
    ok = expect(fg::record_frame_graph(plan, *commands,
                                       std::span<const fg::FrameGraphResourceBinding>{
                                           bindings.data(), plan.resource_count()},
                                       scratch, &diagnostics),
                "the plan records with per-pass diagnostics") &&
         ok;
    commands->submit();
    ok = expect(commands->is_complete(), "the submission completed") && ok;

    double gpu_frame_ms = 0.0;
    ok = expect(commands->gpu_frame_time_ms(gpu_frame_ms) && gpu_frame_ms > 0.0,
                "the frame interval is readable after completion") &&
         ok;
    ok = expect(execution.executed_passes == 2 && execution.transitions >= 1,
                "the execution counters see both passes and the derived transition") &&
         ok;
    ok = expect(timings[0].name == "clear" && timings[1].name == "verify" &&
                    timings[0].cpu_ms >= 0.0 && timings[1].cpu_ms >= 0.0,
                "per-pass CPU timings are in compiled pass order") &&
         ok;
    double gpu_ms = 0.0;
    ok = expect(commands->gpu_pass_time_ms(0, gpu_ms) && gpu_ms > 0.0,
                "the clearing pass produced a nonzero GPU interval") &&
         ok;
    // The second pass records no GPU work, so a fast GPU may stamp both ends with the same tick,
    // which is reported as no sample (rhi::timestamp_interval_ms).
    gpu_ms = 0.0;
    ok = expect(!commands->gpu_pass_time_ms(1, gpu_ms) || gpu_ms > 0.0,
                "the empty pass reports a nonzero interval or no sample") &&
         ok;
    double out_of_range = 0.0;
    ok = expect(!commands->gpu_pass_time_ms(2, out_of_range),
                "a pass beyond the armed count reports no sample") &&
         ok;
    return ok ? 0 : 1;
}

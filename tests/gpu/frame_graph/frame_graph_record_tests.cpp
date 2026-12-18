// SPDX-License-Identifier: MIT
//
// Frame graph execution on the null backend (ADR-146, issue #1854): ordered live pass recording,
// culled pass skipping, and deterministic compiler output without a GPU.

#include "tessera/rendering/frame_graph/compiled_frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph_executor.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <memory>
#include <vector>

namespace {

namespace fg = tessera::rendering::frame_graph;
namespace rhi = tessera::rendering::rhi;

struct RecordFixture {
    rhi::RenderTarget* target = nullptr;
    rhi::Pipeline* pipeline = nullptr;
};

struct PassProbe {
    RecordFixture* fixture = nullptr;
    std::uint32_t marker = 0;
};

// Every live pass records one render-pass draw whose scissor.x and vertex count carry the pass
// source id + marker, so the null command log shows the exact compile order. A culled pass's
// callback is never called, which leaves its marker absent from the log.
void record_probe(void* user, const fg::FrameGraphPassContext& context) {
    auto* probe = static_cast<PassProbe*>(user);
    RecordFixture* fixture = probe->fixture;
    const std::uint32_t id = context.pass.index;
    const bool managed = context.render_pass != fg::kInvalidFrameGraphIndex;
    if (!managed) {
        context.commands->begin_render_pass(
            *fixture->target, rhi::RenderTargetDesc{{64, 64}, rhi::TextureFormat::R8G8B8A8Unorm});
    }
    context.commands->bind_pipeline(*fixture->pipeline);
    context.commands->set_scissor(rhi::Scissor{static_cast<std::int32_t>(probe->marker), 0, 1, 1});
    context.commands->draw(id + 1U);
    if (!managed) {
        context.commands->end_render_pass();
    }
}

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "frame_graph_record: " << message << "\n";
    }
    return condition;
}

fg::ResourceDesc resource_desc(fg::ResourceKind kind, fg::ResourceLifetime lifetime) {
    fg::ResourceDesc desc;
    desc.kind = kind;
    desc.lifetime = lifetime;
    desc.extent = {64, 64};
    return desc;
}

} // namespace

int main() {
    bool ok = true;
    const auto limits = fg::FrameGraphLimits{8, 8, 16, 8, 16, 16};
    fg::FrameGraph graph(limits);
    const fg::ResourceId tex = *graph.add_resource(
        resource_desc(fg::ResourceKind::RenderTarget, fg::ResourceLifetime::Transient));
    const fg::ResourceId mid = *graph.add_resource(
        resource_desc(fg::ResourceKind::RenderTarget, fg::ResourceLifetime::Transient));
    const fg::ResourceId dead = *graph.add_resource(
        resource_desc(fg::ResourceKind::RenderTarget, fg::ResourceLifetime::Transient));
    const fg::ResourceId out = *graph.add_resource(
        resource_desc(fg::ResourceKind::PresentTarget, fg::ResourceLifetime::Imported));

    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    auto target = device->create_render_target(rhi::RenderTargetDesc{{64, 64}});
    auto pipeline = device->create_pipeline(rhi::PipelineDesc{});
    auto commands = device->create_command_list();
    RecordFixture fixture{target.get(), pipeline.get()};
    PassProbe probes[4] = {{&fixture, 10}, {&fixture, 20}, {&fixture, 30}, {&fixture, 40}};

    fg::ResourceAccess tex_write[]{fg::ResourceAccess{tex, fg::ResourceState::ColorAttachment}};
    fg::PassDesc write_tex;
    write_tex.name = "write_tex";
    write_tex.record = &record_probe;
    write_tex.user = &probes[0];
    write_tex.writes = tex_write;
    const fg::PassId write_tex_id = *graph.add_pass(write_tex);

    fg::ResourceAccess dead_write[]{fg::ResourceAccess{dead, fg::ResourceState::ColorAttachment}};
    fg::PassDesc dead_pass;
    dead_pass.name = "dead";
    dead_pass.record = &record_probe;
    dead_pass.user = &probes[1];
    dead_pass.writes = dead_write;
    const auto added_dead = graph.add_pass(dead_pass);
    ok = expect(added_dead.has_value(), "the dead pass is declared") && ok;

    fg::ResourceAccess tex_read[]{fg::ResourceAccess{tex, fg::ResourceState::ShaderRead}};
    fg::ResourceAccess mid_write[]{fg::ResourceAccess{mid, fg::ResourceState::ColorAttachment}};
    fg::PassDesc composite;
    composite.name = "composite";
    composite.record = &record_probe;
    composite.user = &probes[2];
    composite.reads = tex_read;
    composite.writes = mid_write;
    const fg::PassId composite_id = *graph.add_pass(composite);

    fg::ResourceAccess mid_read[]{fg::ResourceAccess{mid, fg::ResourceState::ShaderRead}};
    fg::ResourceAccess out_write[]{fg::ResourceAccess{out, fg::ResourceState::TransferDst}};
    fg::PassDesc present;
    present.kind = fg::PassKind::Present;
    present.name = "present";
    present.record = &record_probe;
    present.user = &probes[3];
    present.reads = mid_read;
    present.writes = out_write;
    const fg::PassId present_id = *graph.add_pass(present);

    fg::CompiledFrameGraph plan(limits);
    fg::CompileDesc desc;
    desc.key.configuration = 7;
    desc.key.generation = 1;
    const auto compiled = plan.compile(graph, desc);
    ok = expect(compiled.has_value() && plan.valid(), "the frame graph compiles") && ok;
    if (!compiled) {
        return 1;
    }
    ok = expect(plan.culled().size() == 1, "the dead pass is culled") && ok;
    std::vector<fg::FrameGraphResourceBinding> bindings(plan.resource_count());
    bindings[tex.index].target = target.get();
    bindings[mid.index].target = target.get();
    bindings[out.index].target = target.get();
    std::vector<rhi::ResourceStateTransition> scratch(limits.max_transitions);
    ok = expect(record_frame_graph(plan, *commands, bindings, scratch),
                "the compiled plan records with bindings and transition scratch") &&
         ok;
    commands->submit();

    auto* null_commands = dynamic_cast<tessera::rendering::null::NullCommandList*>(commands.get());
    ok = expect(null_commands != nullptr, "the null command list records") && ok;
    if (null_commands == nullptr) {
        return 2;
    }
    const auto& stats = null_commands->stats();
    ok = expect(stats.draw_records.size() == 3, "three live pass callbacks record draws") && ok;
    if (stats.draw_records.size() == 3) {
        // Order: write_tex (10), composite (30), present (40). The dead pass (20) never recorded.
        ok =
            expect(stats.draw_records[0].scissor.x == 10 && stats.draw_records[1].scissor.x == 30 &&
                       stats.draw_records[2].scissor.x == 40,
                   "passes record in compiled order and the culled pass is skipped") &&
            ok;
        ok = expect(stats.draw_records[0].vertex_count == write_tex_id.index + 1U &&
                        stats.draw_records[1].vertex_count == composite_id.index + 1U &&
                        stats.draw_records[2].vertex_count == present_id.index + 1U,
                    "each callback receives its pass id") &&
             ok;
    }
    ok = expect(stats.begin_render_passes == 3 && stats.end_render_passes == 3 &&
                    stats.transition_calls == 3 && stats.transitions == 5 &&
                    stats.command_order.size() == 16,
                "three render passes and three batched transition calls record") &&
         ok;
    ok = expect(stats.command_order[0] ==
                        tessera::rendering::null::NullCommandKind::TransitionResources &&
                    stats.command_order[1] ==
                        tessera::rendering::null::NullCommandKind::BeginRenderPass &&
                    stats.command_order[4] ==
                        tessera::rendering::null::NullCommandKind::EndRenderPass,
                "each pass transitions before its render pass and closes after the draw") &&
         ok;
    ok = expect(null_commands->submitted(), "the recorded frame was submitted") && ok;

    // A plan never compiled records nothing and reports failure instead of running stale callbacks.
    fg::CompiledFrameGraph empty_plan(limits);
    auto second_commands = device->create_command_list();
    ok = expect(!record_frame_graph(empty_plan, *second_commands, bindings, scratch),
                "an invalid plan refuses to record") &&
         ok;

    // Compiling the same graph again yields the identical order and culled list.
    fg::CompiledFrameGraph again(limits);
    const auto recompiled = again.compile(graph, desc);
    ok = expect(recompiled.has_value() && again.passes().size() == plan.passes().size() &&
                    again.culled().size() == plan.culled().size(),
                "recompiling is deterministic") &&
         ok;
    if (recompiled) {
        for (std::size_t i = 0; i < plan.passes().size() && i < again.passes().size(); ++i) {
            ok = expect(plan.passes()[i].source == again.passes()[i].source &&
                            plan.passes()[i].queue == again.passes()[i].queue,
                        "recompiled pass order and queues match") &&
                 ok;
        }
    }

    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "frame_graph_record: ok\n";
    return 0;
}

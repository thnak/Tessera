// SPDX-License-Identifier: MIT
//
// Frame graph execution (ADR-146, issue #1854): executor-managed render-pass grouping, batched
// transition recording (pass and terminal) with resource bindings, and atomic refusal when a
// binding, transition or scratch span is invalid. Null backend deterministic oracle.

#include "tessera/rendering/frame_graph/compiled_frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph_executor.hpp"
#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <array>
#include <cstdint>
#include <iterator>
#include <memory>
#include <span>
#include <vector>

namespace {

namespace fg = tessera::rendering::frame_graph;
namespace rhi = tessera::rendering::rhi;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "frame_graph_execute: " << message << "\n";
    }
    return condition;
}

fg::FrameGraphLimits limits() {
    return fg::FrameGraphLimits{8, 8, 32, 8, 32, 32};
}

fg::ResourceDesc target_desc(fg::ResourceState final_state = fg::ResourceState::Undefined) {
    fg::ResourceDesc desc;
    desc.kind = fg::ResourceKind::RenderTarget;
    desc.lifetime = fg::ResourceLifetime::Transient;
    desc.extent = {8, 8};
    desc.final_state = final_state;
    return desc;
}

struct ProbeCall {
    std::uint32_t marker = 0;
    std::uint32_t render_pass = fg::kInvalidFrameGraphIndex;
    bool first = false;
    bool last = false;
    fg::ResourceId attachment{};
};

struct Probe {
    rhi::Pipeline* pipeline = nullptr;
    ProbeCall* calls = nullptr;
    std::size_t* call_count = nullptr;
    std::uint32_t marker = 0;
};

void record_probe(void* user, const fg::FrameGraphPassContext& context) {
    auto* probe = static_cast<Probe*>(user);
    probe->calls[*probe->call_count] =
        ProbeCall{probe->marker, context.render_pass, context.render_pass_first,
                  context.render_pass_last, context.attachment};
    ++*probe->call_count;
    if (context.render_pass != fg::kInvalidFrameGraphIndex) {
        context.commands->bind_pipeline(*probe->pipeline);
        context.commands->set_scissor(
            rhi::Scissor{static_cast<std::int32_t>(probe->marker), 0, 1, 1});
        context.commands->draw(probe->marker + 1U);
    }
}

fg::ResourceAccess write_access(fg::ResourceId id, fg::ResourceState state) {
    return fg::ResourceAccess{id, state};
}

bool test_grouping_and_transitions() {
    bool ok = true;
    fg::FrameGraph graph(limits());
    const fg::ResourceId target_a =
        *graph.add_resource(target_desc(fg::ResourceState::TransferSrc));
    const fg::ResourceId target_b = *graph.add_resource(target_desc());
    fg::ResourceDesc tex_desc;
    tex_desc.kind = fg::ResourceKind::Texture;
    tex_desc.lifetime = fg::ResourceLifetime::Transient;
    tex_desc.extent = {8, 8};
    const fg::ResourceId texture = *graph.add_resource(tex_desc);
    fg::ResourceDesc buf_desc;
    buf_desc.kind = fg::ResourceKind::Buffer;
    buf_desc.lifetime = fg::ResourceLifetime::Transient;
    buf_desc.byte_size = 16;
    buf_desc.final_state = fg::ResourceState::ShaderRead;
    const fg::ResourceId buffer = *graph.add_resource(buf_desc);

    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    auto target_a_rhi = device->create_render_target(rhi::RenderTargetDesc{{8, 8}});
    auto target_b_rhi = device->create_render_target(rhi::RenderTargetDesc{{8, 8}});
    auto pipeline = device->create_pipeline(rhi::PipelineDesc{});
    ProbeCall calls[8]{};
    std::size_t call_count = 0;
    Probe probes[5] = {};
    for (std::size_t i = 0; i < 5; ++i) {
        probes[i] = Probe{pipeline.get(), calls, &call_count, static_cast<std::uint32_t>(i + 1)};
    }

    fg::ResourceAccess a_color[]{write_access(target_a, fg::ResourceState::ColorAttachment)};
    fg::PassDesc p0;
    p0.name = "p0";
    p0.side_effect = true;
    p0.writes = a_color;
    p0.record = &record_probe;
    p0.user = &probes[0];
    const auto p0_id = graph.add_pass(p0);
    fg::PassDesc p1 = p0;
    p1.name = "p1";
    p1.user = &probes[1];
    const auto p1_id = graph.add_pass(p1);

    fg::ResourceAccess b_color[]{write_access(target_b, fg::ResourceState::ColorAttachment)};
    fg::PassDesc p2;
    p2.name = "p2";
    p2.side_effect = true;
    p2.writes = b_color;
    p2.record = &record_probe;
    p2.user = &probes[2];
    const auto p2_id = graph.add_pass(p2);

    // p3 writes target_b again but reads target_a, so its ShaderRead transition splits p2's group.
    fg::ResourceAccess a_read[]{write_access(target_a, fg::ResourceState::ShaderRead)};
    fg::PassDesc p3;
    p3.name = "p3";
    p3.side_effect = true;
    p3.reads = a_read;
    p3.writes = b_color;
    p3.record = &record_probe;
    p3.user = &probes[3];
    const auto p3_id = graph.add_pass(p3);

    fg::ResourceAccess buf_write[]{write_access(buffer, fg::ResourceState::StorageWrite)};
    fg::PassDesc p4;
    p4.kind = fg::PassKind::Compute;
    p4.name = "p4";
    p4.side_effect = true;
    p4.reads = a_read;
    p4.writes = buf_write;
    p4.record = &record_probe;
    p4.user = &probes[4];
    const auto p4_id = graph.add_pass(p4);

    ok = expect(p0_id.has_value() && p1_id.has_value() && p2_id.has_value() && p3_id.has_value() &&
                    p4_id.has_value(),
                "the execution graph is declared") &&
         ok;
    fg::CompiledFrameGraph plan(limits());
    const auto compiled = plan.compile(graph, fg::CompileDesc{});
    ok = expect(compiled.has_value() && plan.valid(), "the execution graph compiles") && ok;
    if (!compiled) {
        return false;
    }
    ok = expect(plan.passes().size() == 5, "five live passes") && ok;
    const fg::RenderPassGroup expected_groups[] = {
        {0, 2, target_a},
        {2, 1, target_b},
        {3, 1, target_b},
    };
    ok = expect(plan.render_passes().size() == 3, "consecutive compatible graphics passes merge") &&
         ok;
    for (std::size_t i = 0; i < plan.render_passes().size() && i < 3; ++i) {
        ok = expect(plan.render_passes()[i] == expected_groups[i],
                    "render-pass group range and attachment match") &&
             ok;
    }
    const std::uint32_t expected_group_of_pass[5] = {0, 0, 1, 2, fg::kInvalidFrameGraphIndex};
    for (std::size_t i = 0; i < plan.passes().size() && i < 5; ++i) {
        ok = expect(plan.passes()[i].render_pass == expected_group_of_pass[i],
                    "each compiled pass carries its group index or invalid") &&
             ok;
        ok = expect(plan.passes()[i].source == fg::PassId{static_cast<std::uint32_t>(i)},
                    "compile order matches declaration order") &&
             ok;
    }
    (void)texture;
    (void)p4_id;

    std::vector<fg::FrameGraphResourceBinding> bindings(plan.resource_count());
    bindings[target_a.index].target = target_a_rhi.get();
    bindings[target_b.index].target = target_b_rhi.get();
    bindings[texture.index].texture = nullptr; // unused; stays unbound
    bindings[buffer.index].buffer = nullptr;   // filled below
    auto rhi_buffer = device->create_buffer(rhi::BufferDesc{16, rhi::BufferUsage::Storage});
    bindings[buffer.index].buffer = rhi_buffer.get();
    std::vector<rhi::ResourceStateTransition> scratch(limits().max_transitions);
    auto commands = device->create_command_list();
    ok = expect(fg::record_frame_graph(plan, *commands, bindings, scratch),
                "the grouped plan records with bindings") &&
         ok;
    commands->submit();

    auto* null_commands = static_cast<tessera::rendering::null::NullCommandList*>(commands.get());
    const auto& stats = null_commands->stats();
    ok = expect(call_count == 5, "every live callback runs once") && ok;
    const std::uint32_t expected_markers[5] = {1, 2, 3, 4, 5};
    for (std::size_t i = 0; i < call_count && i < 5; ++i) {
        ok = expect(calls[i].marker == expected_markers[i], "callbacks run in compile order") && ok;
    }
    ok = expect(calls[0].render_pass == 0 && calls[0].first && !calls[0].last &&
                    calls[0].attachment == target_a,
                "the first grouped pass starts the render pass") &&
         ok;
    ok = expect(calls[1].render_pass == 0 && !calls[1].first && calls[1].last &&
                    calls[1].attachment == target_a,
                "the merged second pass ends the same render pass") &&
         ok;
    ok = expect(calls[2].render_pass == 1 && calls[2].first && calls[2].last &&
                    calls[2].attachment == target_b,
                "a different attachment opens its own group") &&
         ok;
    ok = expect(calls[3].render_pass == 2 && calls[3].first && calls[3].last &&
                    calls[3].attachment == target_b,
                "a transition splits an otherwise matching attachment group") &&
         ok;
    ok = expect(calls[4].render_pass == fg::kInvalidFrameGraphIndex && !calls[4].first &&
                    !calls[4].last,
                "a compute pass is not render-pass grouped") &&
         ok;

    ok = expect(stats.begin_render_passes == 3 && stats.end_render_passes == 3,
                "three groups open three render passes") &&
         ok;
    ok = expect(stats.draw_records.size() == 4, "only grouped passes record draws") && ok;
    if (stats.draw_records.size() == 4) {
        ok =
            expect(stats.draw_records[0].scissor.x == 1 && stats.draw_records[1].scissor.x == 2 &&
                       stats.draw_records[2].scissor.x == 3 && stats.draw_records[3].scissor.x == 4,
                   "draws record in grouped pass order") &&
            ok;
    }
    ok = expect(stats.transition_calls == 5 && stats.transitions == 6,
                "four pass batches and one terminal transition batch record") &&
         ok;
    const fg::ResourceTransition expected_transitions[] = {
        {target_a, fg::ResourceState::Undefined, fg::ResourceState::ColorAttachment},
        {target_b, fg::ResourceState::Undefined, fg::ResourceState::ColorAttachment},
        {target_a, fg::ResourceState::ColorAttachment, fg::ResourceState::ShaderRead},
        {buffer, fg::ResourceState::Undefined, fg::ResourceState::StorageWrite},
        {target_a, fg::ResourceState::ShaderRead, fg::ResourceState::TransferSrc},
        {buffer, fg::ResourceState::StorageWrite, fg::ResourceState::ShaderRead},
    };
    ok = expect(stats.resource_state_transitions.size() == 6,
                "one null transition record per abstract transition") &&
         ok;
    for (std::size_t i = 0; i < stats.resource_state_transitions.size() && i < 6; ++i) {
        const auto& got = stats.resource_state_transitions[i];
        const auto& want = expected_transitions[i];
        const bool target_ok = (want.resource == target_a && got.target == target_a_rhi.get()) ||
                               (want.resource == target_b && got.target == target_b_rhi.get());
        const bool buffer_ok =
            want.resource == buffer && got.buffer == rhi_buffer.get() && got.target == nullptr;
        ok = expect((target_ok || buffer_ok) &&
                        got.before == static_cast<rhi::ResourceState>(want.before) &&
                        got.after == static_cast<rhi::ResourceState>(want.after),
                    "transition resource, bindings, before and after match the plan") &&
             ok;
    }
    using Kind = tessera::rendering::null::NullCommandKind;
    const Kind expected_order[] = {
        Kind::TransitionResources,
        Kind::BeginRenderPass,
        Kind::BindPipeline,
        Kind::Draw,
        Kind::BindPipeline,
        Kind::Draw,
        Kind::EndRenderPass,
        Kind::TransitionResources,
        Kind::BeginRenderPass,
        Kind::BindPipeline,
        Kind::Draw,
        Kind::EndRenderPass,
        Kind::TransitionResources,
        Kind::BeginRenderPass,
        Kind::BindPipeline,
        Kind::Draw,
        Kind::EndRenderPass,
        Kind::TransitionResources,
        Kind::TransitionResources,
        Kind::Submit,
    };
    ok = expect(stats.command_order.size() == std::size(expected_order),
                "the command log has the exact grouped/transitioned length") &&
         ok;
    for (std::size_t i = 0; i < stats.command_order.size() && i < std::size(expected_order); ++i) {
        ok = expect(stats.command_order[i] == expected_order[i],
                    "transitions precede passes; grouped draws share one begin/end") &&
             ok;
    }
    return ok;
}

bool test_atomic_refusals() {
    bool ok = true;
    fg::FrameGraph graph(limits());
    const fg::ResourceId target = *graph.add_resource(target_desc());
    fg::ResourceDesc out_desc;
    out_desc.kind = fg::ResourceKind::PresentTarget;
    out_desc.lifetime = fg::ResourceLifetime::Imported;
    out_desc.extent = {8, 8};
    const fg::ResourceId out = *graph.add_resource(out_desc);
    fg::ResourceAccess write_target[]{write_access(target, fg::ResourceState::ColorAttachment)};
    fg::PassDesc graphics;
    graphics.name = "graphics";
    graphics.side_effect = true;
    graphics.writes = write_target;
    graphics.record = &record_probe;
    const auto added_graphics = graph.add_pass(graphics);
    fg::ResourceAccess write_present[]{write_access(out, fg::ResourceState::Present)};
    fg::PassDesc present;
    present.kind = fg::PassKind::Present;
    present.name = "present";
    present.writes = write_present;
    present.record = &record_probe;
    const auto added_present = graph.add_pass(present);
    ok = expect(added_graphics.has_value() && added_present.has_value(),
                "the refusal graph is declared") &&
         ok;

    fg::CompiledFrameGraph plan(limits());
    const auto compiled = plan.compile(graph, fg::CompileDesc{});
    ok = expect(compiled.has_value(), "the refusal graph compiles") && ok;
    if (!compiled) {
        return false;
    }
    auto device = tessera::rendering::null::create_null_device(rhi::DeviceDesc{});
    auto target_rhi = device->create_render_target(rhi::RenderTargetDesc{{8, 8}});
    auto small_rhi = device->create_render_target(rhi::RenderTargetDesc{{4, 4}});
    auto texture_rhi = device->create_texture(rhi::TextureDesc{{8, 8}});
    rhi::PipelineDesc pipeline_desc;
    pipeline_desc.sample_count = 1;
    auto pipeline = device->create_pipeline(pipeline_desc);
    ProbeCall calls[2]{};
    std::size_t call_count = 0;
    Probe probes[2] = {};
    probes[0] = Probe{pipeline.get(), calls, &call_count, 1};
    probes[1] = probes[0];
    probes[1].marker = 2;
    (void)probes;

    std::vector<fg::FrameGraphResourceBinding> bindings(plan.resource_count());
    bindings[target.index].target = target_rhi.get();
    bindings[out.index].target = target_rhi.get();
    std::vector<rhi::ResourceStateTransition> scratch(limits().max_transitions);

    const auto records_nothing = [&](rhi::CommandList& commands) {
        auto* null_commands = static_cast<tessera::rendering::null::NullCommandList*>(&commands);
        const auto& stats = null_commands->stats();
        return stats.command_order.empty() && stats.begin_render_passes == 0 &&
               stats.transition_calls == 0;
    };
    {
        auto commands = device->create_command_list();
        ok = expect(!fg::record_frame_graph(plan, *commands,
                                            std::span<const fg::FrameGraphResourceBinding>(
                                                bindings.data(), bindings.size() - 1),
                                            scratch),
                    "a short bindings span is refused") &&
             ok;
        ok = expect(records_nothing(*commands), "a binding refusal records nothing") && ok;
    }
    {
        auto commands = device->create_command_list();
        auto missing = bindings;
        missing[target.index] = {};
        ok = expect(!fg::record_frame_graph(plan, *commands, missing, scratch),
                    "a missing used-resource binding is refused") &&
             ok;
        ok = expect(records_nothing(*commands), "the missing binding records nothing") && ok;
    }
    {
        auto commands = device->create_command_list();
        auto wrong_kind = bindings;
        wrong_kind[target.index] = {};
        wrong_kind[target.index].texture = texture_rhi.get();
        ok = expect(!fg::record_frame_graph(plan, *commands, wrong_kind, scratch),
                    "a binding of the wrong resource kind is refused") &&
             ok;
        ok = expect(records_nothing(*commands), "the wrong-kind binding records nothing") && ok;
    }
    {
        auto commands = device->create_command_list();
        auto wrong_extent = bindings;
        wrong_extent[target.index].target = small_rhi.get();
        ok = expect(!fg::record_frame_graph(plan, *commands, wrong_extent, scratch),
                    "a binding whose extent differs from the descriptor is refused") &&
             ok;
        ok = expect(records_nothing(*commands), "the extent mismatch records nothing") && ok;
    }
    {
        auto commands = device->create_command_list();
        ok = expect(!fg::record_frame_graph(plan, *commands, bindings, {}),
                    "empty transition scratch is refused when transitions exist") &&
             ok;
        ok = expect(records_nothing(*commands), "the scratch refusal records nothing") && ok;
    }
    {
        auto commands = device->create_command_list();
        const auto present_refused = fg::record_frame_graph(plan, *commands, bindings, scratch);
        ok = expect(!present_refused,
                    "a Present transition on a non-presentable binding is refused") &&
             ok;
        ok = expect(records_nothing(*commands), "the transition refusal records nothing") && ok;
    }
    // The graphics pass alone still records on the null target once Present is out of the plan.
    fg::CompiledFrameGraph valid_plan(limits());
    fg::FrameGraph valid_graph(limits());
    const fg::ResourceId only = *valid_graph.add_resource(target_desc());
    fg::ResourceAccess only_write[]{write_access(only, fg::ResourceState::ColorAttachment)};
    fg::PassDesc only_pass;
    only_pass.name = "only";
    only_pass.side_effect = true;
    only_pass.writes = only_write;
    only_pass.record = &record_probe;
    only_pass.user = &probes[0];
    const auto added_only = valid_graph.add_pass(only_pass);
    const auto valid_compiled = valid_plan.compile(valid_graph, fg::CompileDesc{});
    if (added_only && valid_compiled) {
        auto commands = device->create_command_list();
        std::vector<fg::FrameGraphResourceBinding> only_bindings(1);
        only_bindings[0].target = target_rhi.get();
        ok = expect(fg::record_frame_graph(valid_plan, *commands, only_bindings, scratch),
                    "the valid pass records after the refusals") &&
             ok;
    } else {
        ok = expect(false, "the valid refusal control graph compiles") && ok;
    }
    return ok;
}

} // namespace

int main() {
    bool ok = test_grouping_and_transitions();
    ok = test_atomic_refusals() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "frame_graph_execute: ok\n";
    return 0;
}

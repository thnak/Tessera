// SPDX-License-Identifier: MIT
//
// Render-pass grouping rules (ADR-146, issue #1854): compatible adjacent Graphics passes merge;
// a non-Graphics/custom pass, a self-managed pass that records its own render pass, a transition,
// multiple color attachments, a depth-attachment write or a different attachment each break the
// group.

#include "tessera/rendering/frame_graph/compiled_frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>

namespace {

namespace fg = tessera::rendering::frame_graph;

void noop_record(void*, const fg::FrameGraphPassContext&) {}

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "frame_graph_grouping: " << message << "\n";
    }
    return condition;
}

fg::ResourceDesc target_desc() {
    fg::ResourceDesc desc;
    desc.kind = fg::ResourceKind::RenderTarget;
    desc.lifetime = fg::ResourceLifetime::Transient;
    desc.extent = {64, 64};
    return desc;
}

fg::ResourceDesc texture_desc() {
    fg::ResourceDesc desc;
    desc.kind = fg::ResourceKind::Texture;
    desc.lifetime = fg::ResourceLifetime::Transient;
    desc.extent = {64, 64};
    return desc;
}

fg::PassDesc pass(fg::PassKind kind, std::span<const fg::ResourceAccess> reads,
                  std::span<const fg::ResourceAccess> writes) {
    fg::PassDesc desc;
    desc.kind = kind;
    desc.side_effect = true;
    desc.name = "pass";
    desc.reads = reads;
    desc.writes = writes;
    desc.record = &noop_record;
    return desc;
}

} // namespace

int main() {
    bool ok = true;
    const fg::FrameGraphLimits limits{8, 9, 32, 8, 32, 32};
    fg::FrameGraph graph(limits);
    const fg::ResourceId a = *graph.add_resource(target_desc());
    const fg::ResourceId b = *graph.add_resource(target_desc());
    const fg::ResourceId depth = *graph.add_resource(target_desc());
    const fg::ResourceId texture = *graph.add_resource(texture_desc());
    fg::ResourceAccess a_color[]{fg::ResourceAccess{a, fg::ResourceState::ColorAttachment}};
    fg::ResourceAccess a_tex[]{
        fg::ResourceAccess{a, fg::ResourceState::ColorAttachment},
        fg::ResourceAccess{texture, fg::ResourceState::StorageWrite},
    };
    fg::ResourceAccess ab_color[]{
        fg::ResourceAccess{a, fg::ResourceState::ColorAttachment},
        fg::ResourceAccess{b, fg::ResourceState::ColorAttachment},
    };
    fg::ResourceAccess a_depth[]{
        fg::ResourceAccess{a, fg::ResourceState::ColorAttachment},
        fg::ResourceAccess{depth, fg::ResourceState::DepthAttachment},
    };
    fg::ResourceAccess b_read[]{fg::ResourceAccess{b, fg::ResourceState::ShaderRead}};

    const auto p0 = graph.add_pass(pass(fg::PassKind::Graphics, {}, a_color));
    const auto p1 = graph.add_pass(pass(fg::PassKind::Graphics, {}, a_color));
    const auto p2 = graph.add_pass(pass(fg::PassKind::Graphics, {}, a_tex));
    const auto p3 = graph.add_pass(pass(fg::PassKind::Graphics, {}, ab_color));
    const auto p4 = graph.add_pass(pass(fg::PassKind::Graphics, {}, a_depth));
    const auto p5 = graph.add_pass(pass(fg::PassKind::Custom, {}, a_color));
    const auto p6 = graph.add_pass(pass(fg::PassKind::Graphics, b_read, a_color));
    const auto p7 = graph.add_pass(pass(fg::PassKind::Graphics, {}, a_color));
    // A self-managed Graphics pass records its own render pass, so it must never be wrapped in a
    // managed RenderPassGroup even though its attachment is otherwise compatible.
    fg::PassDesc p8_desc = pass(fg::PassKind::Graphics, {}, a_color);
    p8_desc.self_managed = true;
    const auto p8 = graph.add_pass(p8_desc);
    ok = expect(p0 && p1 && p2 && p3 && p4 && p5 && p6 && p7 && p8,
                "the grouping graph is declared") &&
         ok;

    fg::CompiledFrameGraph plan(limits);
    const auto compiled = plan.compile(graph, fg::CompileDesc{});
    ok = expect(compiled.has_value() && plan.valid() && plan.passes().size() == 9,
                "the grouping graph compiles with nine live passes") &&
         ok;
    if (!compiled || plan.passes().size() != 9) {
        return 1;
    }
    const fg::RenderPassGroup expected[] = {
        {0, 2, a},
        {2, 1, a},
        {6, 2, a},
    };
    ok = expect(plan.render_passes().size() == 3, "exactly three render-pass groups form") && ok;
    for (std::size_t i = 0; i < plan.render_passes().size() && i < 3; ++i) {
        ok = expect(plan.render_passes()[i] == expected[i],
                    "group range and attachment match the compatibility rules") &&
             ok;
    }
    const std::uint32_t expected_group[9] = {0,
                                             0,
                                             1,
                                             fg::kInvalidFrameGraphIndex,
                                             fg::kInvalidFrameGraphIndex,
                                             fg::kInvalidFrameGraphIndex,
                                             2,
                                             2,
                                             fg::kInvalidFrameGraphIndex};
    for (std::size_t i = 0; i < plan.passes().size() && i < 9; ++i) {
        ok = expect(plan.passes()[i].source == fg::PassId{static_cast<std::uint32_t>(i)} &&
                        plan.passes()[i].render_pass == expected_group[i],
                    "each pass records its group or the invalid marker") &&
             ok;
    }
    // p0/p1 merge; p2 breaks on its texture transition; p3/p4 are ineligible for two color
    // attachments and a depth-attachment write; p5 is Custom; p6 starts a new group on its read
    // transition and p7 merges with it; p8 is self-managed and stays ungrouped.
    ok = expect(plan.passes()[2].transition_count == 1 && plan.passes()[6].transition_count == 1,
                "transition-bearing passes still compile with derived transitions") &&
         ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "frame_graph_grouping: ok\n";
    return 0;
}

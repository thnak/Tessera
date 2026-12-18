// SPDX-License-Identifier: MIT
//
// Frame graph resource planning (ADR-146, issue #1854): abstract transition derivation per pass
// and terminal transitions, transient lifetimes, pooled bucket slots and memory-aliasing groups.

#include "tessera/rendering/frame_graph/compiled_frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>

namespace {

namespace fg = tessera::rendering::frame_graph;

void noop_record(void*, const fg::FrameGraphPassContext&) {}

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "frame_graph_resources: " << message << "\n";
    }
    return condition;
}

fg::FrameGraphLimits limits() {
    return fg::FrameGraphLimits{16, 16, 64, 16, 64, 64};
}

fg::ResourceDesc make_resource(fg::ResourceKind kind, fg::ResourceLifetime lifetime,
                               fg::ResourceState initial = fg::ResourceState::Undefined,
                               fg::ResourceState final_state = fg::ResourceState::Undefined) {
    fg::ResourceDesc desc;
    desc.kind = kind;
    desc.lifetime = lifetime;
    desc.extent = {64, 64};
    desc.initial_state = initial;
    desc.final_state = final_state;
    if (kind == fg::ResourceKind::Buffer) {
        desc.extent = {};
        desc.byte_size = 64;
    }
    return desc;
}

fg::PassDesc make_pass(fg::PassKind kind = fg::PassKind::Graphics, bool side_effect = false) {
    fg::PassDesc desc;
    desc.kind = kind;
    desc.side_effect = side_effect;
    desc.name = "pass";
    desc.record = &noop_record;
    return desc;
}

bool test_val_state_validation() {
    fg::FrameGraph graph(limits());
    fg::ResourceDesc bad = make_resource(fg::ResourceKind::Buffer, fg::ResourceLifetime::Transient);
    bad.initial_state = fg::ResourceState::ColorAttachment;
    const auto rejected = graph.add_resource(bad);
    bool ok = expect(!rejected.has_value() &&
                         rejected.error().code == fg::FrameGraphErrorCode::InvalidResourceDesc,
                     "an invalid initial state is rejected") &&
              true;
    fg::ResourceDesc good =
        make_resource(fg::ResourceKind::RenderTarget, fg::ResourceLifetime::Transient,
                      fg::ResourceState::ColorAttachment, fg::ResourceState::TransferSrc);
    ok = expect(graph.add_resource(good).has_value(),
                "valid initial and final states are accepted") &&
         ok;
    return ok;
}

bool test_transitions() {
    bool ok = true;
    fg::FrameGraph graph(limits());
    const fg::ResourceId tex = *graph.add_resource(
        make_resource(fg::ResourceKind::Texture, fg::ResourceLifetime::Transient,
                      fg::ResourceState::Undefined, fg::ResourceState::TransferSrc));
    const fg::ResourceId mid = *graph.add_resource(
        make_resource(fg::ResourceKind::RenderTarget, fg::ResourceLifetime::Transient,
                      fg::ResourceState::Undefined, fg::ResourceState::TransferSrc));
    const fg::ResourceId out = *graph.add_resource(
        make_resource(fg::ResourceKind::PresentTarget, fg::ResourceLifetime::Imported,
                      fg::ResourceState::Undefined, fg::ResourceState::Present));
    const fg::ResourceId ext = *graph.add_resource(
        make_resource(fg::ResourceKind::ExternalTexture, fg::ResourceLifetime::Imported,
                      fg::ResourceState::ShaderRead, fg::ResourceState::ShaderRead));

    fg::ResourceAccess tex_store[]{fg::ResourceAccess{tex, fg::ResourceState::StorageWrite}};
    fg::PassDesc p0 = make_pass();
    p0.name = "p0";
    p0.writes = tex_store;
    const fg::PassId id0 = *graph.add_pass(p0);

    fg::ResourceAccess tex_read[]{fg::ResourceAccess{tex, fg::ResourceState::ShaderRead}};
    fg::ResourceAccess mid_write[]{fg::ResourceAccess{mid, fg::ResourceState::ColorAttachment}};
    fg::PassDesc p1 = make_pass();
    p1.name = "p1";
    p1.reads = tex_read;
    p1.writes = mid_write;
    const fg::PassId id1 = *graph.add_pass(p1);

    fg::ResourceAccess mid_read[]{fg::ResourceAccess{mid, fg::ResourceState::ShaderRead}};
    fg::ResourceAccess ext_read[]{fg::ResourceAccess{ext, fg::ResourceState::ShaderRead}};
    fg::ResourceAccess out_write[]{fg::ResourceAccess{out, fg::ResourceState::Present}};
    fg::PassDesc p2 = make_pass(fg::PassKind::Present);
    p2.name = "p2";
    p2.reads = {mid_read, 1};
    p2.writes = out_write;
    // A second pass reading mid in the same state emits no transition; ext is already
    // ShaderRead in its imported initial state, so reading it emits none either.
    fg::PassDesc p2_ext = p2;
    fg::ResourceAccess p2_reads[]{mid_read[0], ext_read[0]};
    p2_ext.reads = p2_reads;
    const fg::PassId id2 = *graph.add_pass(p2_ext);

    fg::PassDesc p3 = make_pass(fg::PassKind::Custom, true);
    p3.name = "p3";
    p3.reads = mid_read;
    const fg::PassId id3 = *graph.add_pass(p3);

    fg::CompiledFrameGraph plan(limits());
    const auto compiled = plan.compile(graph, fg::CompileDesc{});
    ok = expect(compiled.has_value() && plan.valid(), "the transition graph compiles") && ok;
    if (!compiled) {
        return false;
    }
    ok = expect(plan.passes().size() == 4, "four live passes") && ok;
    const fg::PassId expected_order[] = {id0, id1, id2, id3};
    for (std::size_t i = 0; i < 4 && i < plan.passes().size(); ++i) {
        ok = expect(plan.passes()[i].source == expected_order[i], "passes stay in order") && ok;
    }
    if (plan.passes().size() != 4) {
        return false;
    }
    const auto t0 = plan.transitions(plan.passes()[0]);
    ok = expect(t0.size() == 1 && t0[0] == fg::ResourceTransition{tex, fg::ResourceState::Undefined,
                                                                  fg::ResourceState::StorageWrite},
                "the first use transitions from Undefined to the storage write state") &&
         ok;
    const auto t1 = plan.transitions(plan.passes()[1]);
    ok = expect(t1.size() == 2 &&
                    t1[0] == fg::ResourceTransition{tex, fg::ResourceState::StorageWrite,
                                                    fg::ResourceState::ShaderRead} &&
                    t1[1] == fg::ResourceTransition{mid, fg::ResourceState::Undefined,
                                                    fg::ResourceState::ColorAttachment},
                "two transitions in one pass are batched in resource order") &&
         ok;
    const auto t2 = plan.transitions(plan.passes()[2]);
    ok = expect(t2.size() == 2 &&
                    t2[0] == fg::ResourceTransition{mid, fg::ResourceState::ColorAttachment,
                                                    fg::ResourceState::ShaderRead} &&
                    t2[1] == fg::ResourceTransition{out, fg::ResourceState::Undefined,
                                                    fg::ResourceState::Present},
                "a same-state read and an initial-state read emit no transition") &&
         ok;
    ok = expect(plan.transitions(plan.passes()[3]).empty(),
                "a consecutive read in the same state emits no transition") &&
         ok;
    const auto terminal = plan.terminal_transitions();
    ok = expect(terminal.size() == 2 &&
                    terminal[0] == fg::ResourceTransition{tex, fg::ResourceState::ShaderRead,
                                                          fg::ResourceState::TransferSrc} &&
                    terminal[1] == fg::ResourceTransition{mid, fg::ResourceState::ShaderRead,
                                                          fg::ResourceState::TransferSrc},
                "terminal transitions restore each declared final state in resource order") &&
         ok;

    // A plan with too few transition slots reports CapacityExceeded.
    fg::CompiledFrameGraph tight(fg::FrameGraphLimits{16, 16, 64, 16, 64, 2});
    const auto overflow = tight.compile(graph, fg::CompileDesc{});
    ok = expect(!overflow.has_value() &&
                    overflow.error().code == fg::FrameGraphErrorCode::CapacityExceeded &&
                    !tight.valid(),
                "a too-small transition capacity is reported") &&
         ok;
    return ok;
}

bool test_transient_planning() {
    bool ok = true;
    fg::FrameGraph graph(limits());
    const fg::ResourceId a = *graph.add_resource(
        make_resource(fg::ResourceKind::RenderTarget, fg::ResourceLifetime::Transient));
    const fg::ResourceId b = *graph.add_resource(
        make_resource(fg::ResourceKind::RenderTarget, fg::ResourceLifetime::Transient));
    const fg::ResourceId c = *graph.add_resource(
        make_resource(fg::ResourceKind::RenderTarget, fg::ResourceLifetime::Transient));
    fg::ResourceDesc large =
        make_resource(fg::ResourceKind::RenderTarget, fg::ResourceLifetime::Transient);
    large.extent = {128, 128};
    const fg::ResourceId d = *graph.add_resource(large);
    const fg::ResourceId e = *graph.add_resource(
        make_resource(fg::ResourceKind::Buffer, fg::ResourceLifetime::Transient));
    (void)graph.add_resource(
        make_resource(fg::ResourceKind::RenderTarget, fg::ResourceLifetime::Transient));

    fg::ResourceAccess write_a[]{fg::ResourceAccess{a, fg::ResourceState::ColorAttachment}};
    fg::PassDesc p0 = make_pass(fg::PassKind::Custom, true);
    p0.writes = write_a;
    const auto p0_id = graph.add_pass(p0);
    ok = expect(p0_id.has_value(), "p0 is accepted") && ok;

    fg::ResourceAccess write_b[]{fg::ResourceAccess{b, fg::ResourceState::ColorAttachment},
                                 fg::ResourceAccess{d, fg::ResourceState::ColorAttachment}};
    fg::PassDesc p1 = make_pass(fg::PassKind::Custom, true);
    p1.writes = write_b;
    const auto p1_id = graph.add_pass(p1);
    ok = expect(p1_id.has_value(), "p1 is accepted") && ok;

    fg::ResourceAccess read_a[]{fg::ResourceAccess{a, fg::ResourceState::ShaderRead}};
    fg::PassDesc p2 = make_pass(fg::PassKind::Custom, true);
    p2.reads = read_a;
    const auto p2_id = graph.add_pass(p2);
    ok = expect(p2_id.has_value(), "p2 is accepted") && ok;

    fg::ResourceAccess write_c[]{fg::ResourceAccess{c, fg::ResourceState::ColorAttachment}};
    fg::PassDesc p3 = make_pass(fg::PassKind::Custom, true);
    p3.writes = write_c;
    const auto p3_id = graph.add_pass(p3);
    ok = expect(p3_id.has_value(), "p3 is accepted") && ok;

    fg::ResourceAccess read_c[]{fg::ResourceAccess{c, fg::ResourceState::ShaderRead}};
    fg::PassDesc p4 = make_pass(fg::PassKind::Custom, true);
    p4.reads = read_c;
    const auto p4_id = graph.add_pass(p4);
    ok = expect(p4_id.has_value(), "p4 is accepted") && ok;

    fg::ResourceAccess write_e[]{fg::ResourceAccess{e, fg::ResourceState::TransferDst}};
    fg::PassDesc p5 = make_pass(fg::PassKind::Custom, true);
    p5.writes = write_e;
    const auto p5_id = graph.add_pass(p5);
    ok = expect(p5_id.has_value(), "p5 is accepted") && ok;

    fg::CompileDesc no_alias;
    fg::CompiledFrameGraph plain(limits());
    auto compiled = plain.compile(graph, no_alias);
    ok = expect(compiled.has_value(), "the transient graph compiles") && ok;
    if (!compiled) {
        return false;
    }
    ok = expect(plain.transients().size() == 5, "only live transient resources are planned") && ok;
    if (plain.transients().size() != 5) {
        return false;
    }
    const fg::TransientAllocation expected[] = {
        {a, 0, 2, 0, fg::kInvalidFrameGraphIndex}, {b, 1, 1, 1, fg::kInvalidFrameGraphIndex},
        {d, 1, 1, 0, fg::kInvalidFrameGraphIndex}, {c, 3, 4, 0, fg::kInvalidFrameGraphIndex},
        {e, 5, 5, 0, fg::kInvalidFrameGraphIndex},
    };
    for (std::size_t i = 0; i < 5; ++i) {
        const fg::TransientAllocation& got = plain.transients()[i];
        ok = expect(got.resource == expected[i].resource &&
                        got.first_pass == expected[i].first_pass &&
                        got.last_pass == expected[i].last_pass &&
                        got.pool_slot == expected[i].pool_slot &&
                        got.alias_group == expected[i].alias_group,
                    "transient lifetime, pool slot and alias group match the plan") &&
             ok;
    }

    fg::CompileDesc alias;
    alias.key.capabilities = fg::kCapabilityMemoryAliasing;
    compiled = plain.compile(graph, alias);
    ok = expect(compiled.has_value() && plain.transients().size() == 5,
                "the aliasing plan compiles") &&
         ok;
    if (!compiled || plain.transients().size() != 5) {
        return false;
    }
    const std::uint32_t groups[5] = {0, 1, 2, 0, 3};
    for (std::size_t i = 0; i < 5; ++i) {
        ok = expect(plain.transients()[i].alias_group == groups[i],
                    "disjoint same-bucket transients share an alias group; overlapping or "
                    "different-bucket ones do not") &&
             ok;
    }

    // Aliasing groups require the capability: without it they are invalid again.
    compiled = plain.compile(graph, no_alias);
    ok = expect(compiled.has_value() && plain.transients().size() == 5 &&
                    plain.transients()[0].alias_group == fg::kInvalidFrameGraphIndex,
                "compiling without the capability clears alias groups") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = test_val_state_validation() && ok;
    ok = test_transitions() && ok;
    ok = test_transient_planning() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "frame_graph_resources: ok\n";
    return 0;
}

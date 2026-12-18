// SPDX-License-Identifier: MIT
//
// Frame graph compiler (ADR-146, issue #1854): dependency ordering (RAW/WAR/WAW and explicit
// edges), deterministic tie-break, cycle detection, queue resolution, persistent roots and the
// compile-plan cache. Pure deterministic C++ over the null RHI types.

#include "tessera/rendering/frame_graph/compiled_frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph.hpp"
#include "tessera/rendering/frame_graph/frame_graph_plan_cache.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>

namespace {

namespace fg = tessera::rendering::frame_graph;
namespace rhi = tessera::rendering::rhi;

void noop_record(void*, const fg::FrameGraphPassContext&) {}

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "frame_graph_order: " << message << "\n";
    }
    return condition;
}

fg::FrameGraphLimits limits() {
    return fg::FrameGraphLimits{16, 16, 64, 16, 64, 64};
}

fg::ResourceDesc resource(fg::ResourceKind kind, fg::ResourceLifetime lifetime) {
    fg::ResourceDesc desc;
    desc.kind = kind;
    desc.lifetime = lifetime;
    desc.extent = {64, 64};
    if (kind == fg::ResourceKind::Buffer) {
        desc.extent = {};
        desc.byte_size = 64;
    }
    return desc;
}

fg::PassDesc pass(fg::PassKind kind, bool side_effect, fg::Queue queue = fg::Queue::Graphics) {
    fg::PassDesc desc;
    desc.kind = kind;
    desc.queue = queue;
    desc.name = "pass";
    desc.side_effect = side_effect;
    desc.record = &noop_record;
    return desc;
}

template<typename T>
bool expect_error(const std::expected<T, fg::FrameGraphError>& result, fg::FrameGraphErrorCode code,
                  const char* message) {
    return expect(!result.has_value() && result.error().code == code, message);
}

bool test_explicit_edges_and_war_waw() {
    bool ok = true;
    // Explicit edge reorders two independent roots.
    {
        fg::FrameGraph graph(limits());
        const fg::ResourceId a = *graph.add_resource(
            resource(fg::ResourceKind::Texture, fg::ResourceLifetime::Transient));
        const fg::ResourceId b = *graph.add_resource(
            resource(fg::ResourceKind::Texture, fg::ResourceLifetime::Transient));
        fg::ResourceAccess write_a[]{fg::ResourceAccess{a, fg::ResourceState::TransferDst}};
        fg::ResourceAccess write_b[]{fg::ResourceAccess{b, fg::ResourceState::TransferDst}};
        fg::PassDesc pa = pass(fg::PassKind::Graphics, true);
        pa.writes = write_a;
        fg::PassDesc pb = pass(fg::PassKind::Graphics, true);
        pb.writes = write_b;
        const fg::PassId first = *graph.add_pass(pa);
        const fg::PassId second = *graph.add_pass(pb);
        ok = expect(graph.add_dependency(second, first).has_value(),
                    "an explicit dependency between existing passes is accepted") &&
             ok;
        fg::CompiledFrameGraph plan(limits());
        const auto compiled = plan.compile(graph, fg::CompileDesc{});
        ok = expect(compiled.has_value() && plan.passes().size() == 2 &&
                        plan.passes()[0].source == second && plan.passes()[1].source == first,
                    "an explicit edge runs the dependent pass first") &&
             ok;
    }
    // RAW, WAR and WAW edges over one resource.
    {
        fg::FrameGraph graph(limits());
        const fg::ResourceId texture = *graph.add_resource(
            resource(fg::ResourceKind::Texture, fg::ResourceLifetime::Transient));
        const fg::ResourceId out = *graph.add_resource(
            resource(fg::ResourceKind::PresentTarget, fg::ResourceLifetime::Imported));
        fg::ResourceAccess write1[]{fg::ResourceAccess{texture, fg::ResourceState::TransferDst}};
        fg::PassDesc p0 = pass(fg::PassKind::Graphics, false);
        p0.writes = write1;
        const fg::PassId id0 = *graph.add_pass(p0);
        fg::ResourceAccess read1[]{fg::ResourceAccess{texture, fg::ResourceState::ShaderRead}};
        fg::PassDesc p1 = pass(fg::PassKind::Graphics, true);
        p1.reads = read1;
        const fg::PassId id1 = *graph.add_pass(p1);
        fg::ResourceAccess write2[]{fg::ResourceAccess{texture, fg::ResourceState::TransferDst}};
        fg::PassDesc p2 = pass(fg::PassKind::Graphics, false);
        p2.writes = write2;
        const fg::PassId id2 = *graph.add_pass(p2);
        fg::ResourceAccess out_write[]{fg::ResourceAccess{out, fg::ResourceState::Present}};
        fg::PassDesc p3 = pass(fg::PassKind::Present, false);
        p3.reads = read1;
        p3.writes = out_write;
        const fg::PassId id3 = *graph.add_pass(p3);
        fg::CompiledFrameGraph plan(limits());
        const auto compiled = plan.compile(graph, fg::CompileDesc{});
        ok = expect(compiled.has_value() && plan.passes().size() == 4,
                    "the WAR/WAW/RAW graph compiles") &&
             ok;
        if (compiled) {
            const fg::PassId expected[] = {id0, id1, id2, id3};
            for (std::size_t i = 0; i < 4 && i < plan.passes().size(); ++i) {
                ok = expect(plan.passes()[i].source == expected[i],
                            "RAW/WAR/WAW order is declaration order") &&
                     ok;
            }
            ok = expect(plan.edge_count() == 4, "the plan reports RAW/WAR/WAW edges") && ok;
        }
    }
    return ok;
}

bool test_cycle_detection() {
    fg::FrameGraph graph(limits());
    const fg::ResourceId texture =
        *graph.add_resource(resource(fg::ResourceKind::Texture, fg::ResourceLifetime::Transient));
    const fg::ResourceId out = *graph.add_resource(
        resource(fg::ResourceKind::PresentTarget, fg::ResourceLifetime::Imported));
    fg::ResourceAccess write_t[]{fg::ResourceAccess{texture, fg::ResourceState::TransferDst}};
    fg::PassDesc writer = pass(fg::PassKind::Graphics, false);
    writer.name = "writer";
    writer.writes = write_t;
    const fg::PassId writer_id = *graph.add_pass(writer);
    fg::ResourceAccess read_t[]{fg::ResourceAccess{texture, fg::ResourceState::ShaderRead}};
    fg::ResourceAccess write_out[]{fg::ResourceAccess{out, fg::ResourceState::Present}};
    fg::PassDesc present = pass(fg::PassKind::Present, false);
    present.name = "present";
    present.reads = read_t;
    present.writes = write_out;
    const fg::PassId present_id = *graph.add_pass(present);
    bool ok = expect(graph.add_dependency(present_id, writer_id).has_value(),
                     "the backwards edge is accepted");
    fg::CompiledFrameGraph plan(limits());
    const auto compiled = plan.compile(graph, fg::CompileDesc{});
    ok = expect_error(compiled, fg::FrameGraphErrorCode::DependencyCycle,
                      "a cycle between a data edge and an explicit edge is reported") &&
         ok;
    ok = expect(!plan.valid(), "a failed compile leaves the plan invalid") && ok;
    return ok;
}

bool test_queue_resolution_and_persistent_roots() {
    bool ok = true;
    fg::FrameGraph graph(limits());
    const fg::ResourceId texture =
        *graph.add_resource(resource(fg::ResourceKind::Texture, fg::ResourceLifetime::Transient));
    const fg::ResourceId out = *graph.add_resource(
        resource(fg::ResourceKind::PresentTarget, fg::ResourceLifetime::Imported));
    fg::ResourceAccess write_storage[]{
        fg::ResourceAccess{texture, fg::ResourceState::StorageWrite}};
    fg::PassDesc compute = pass(fg::PassKind::Compute, false, fg::Queue::Compute);
    compute.name = "compute";
    compute.writes = write_storage;
    const fg::PassId compute_id = *graph.add_pass(compute);
    fg::ResourceAccess read_t[]{fg::ResourceAccess{texture, fg::ResourceState::ShaderRead}};
    fg::ResourceAccess write_out[]{fg::ResourceAccess{out, fg::ResourceState::Present}};
    fg::PassDesc present = pass(fg::PassKind::Present, false);
    present.name = "present";
    present.reads = read_t;
    present.writes = write_out;
    const fg::PassId present_id = *graph.add_pass(present);
    (void)present_id;

    fg::CompileDesc desc;
    desc.key.generation = 1;
    fg::CompiledFrameGraph plan(limits());
    auto compiled = plan.compile(graph, desc);
    ok = expect(compiled.has_value() && plan.passes()[0].source == compute_id &&
                    plan.passes()[0].queue == fg::Queue::Graphics,
                "without async compute a compute pass executes on the graphics queue") &&
         ok;
    desc.key.capabilities = fg::kCapabilityMemoryAliasing;
    compiled = plan.compile(graph, desc);
    ok = expect(compiled.has_value() && plan.passes()[0].queue == fg::Queue::Graphics,
                "an unrelated capability does not enable the compute queue") &&
         ok;
    desc.key.capabilities = fg::kCapabilityAsyncCompute;
    compiled = plan.compile(graph, desc);
    ok = expect(compiled.has_value() && plan.passes()[0].queue == fg::Queue::Compute,
                "with async compute the compute pass keeps the compute queue") &&
         ok;

    // A transfer pass has no transfer queue in V1: it executes on graphics even when declared
    // Transfer. A write to an imported/persistent resource makes its pass a root.
    fg::FrameGraph transfer_graph(limits());
    const fg::ResourceId src = *transfer_graph.add_resource(
        resource(fg::ResourceKind::ExternalTexture, fg::ResourceLifetime::Imported));
    const fg::ResourceId dst = *transfer_graph.add_resource(
        resource(fg::ResourceKind::Buffer, fg::ResourceLifetime::Persistent));
    fg::ResourceAccess src_read[]{fg::ResourceAccess{src, fg::ResourceState::ShaderRead}};
    fg::ResourceAccess dst_write[]{fg::ResourceAccess{dst, fg::ResourceState::TransferDst}};
    fg::PassDesc transfer = pass(fg::PassKind::Transfer, false, fg::Queue::Transfer);
    transfer.name = "transfer";
    transfer.reads = src_read;
    transfer.writes = dst_write;
    const fg::PassId transfer_id = *transfer_graph.add_pass(transfer);
    fg::CompiledFrameGraph transfer_plan(limits());
    const auto transfer_compiled = transfer_plan.compile(transfer_graph, fg::CompileDesc{});
    ok = expect(transfer_compiled.has_value() && transfer_plan.passes().size() == 1 &&
                    transfer_plan.passes()[0].source == transfer_id &&
                    transfer_plan.passes()[0].queue == fg::Queue::Graphics,
                "a transfer pass writes a persistent resource and runs on graphics") &&
         ok;
    return ok;
}

bool test_plan_cache_and_capacity() {
    bool ok = true;
    fg::FrameGraph graph(limits());
    const fg::ResourceId out = *graph.add_resource(
        resource(fg::ResourceKind::PresentTarget, fg::ResourceLifetime::Imported));
    fg::ResourceAccess out_write[]{fg::ResourceAccess{out, fg::ResourceState::Present}};
    fg::PassDesc present = pass(fg::PassKind::Present, false);
    present.name = "present";
    present.writes = out_write;
    const auto added_present = graph.add_pass(present);
    ok = expect(added_present.has_value(), "the present pass is accepted") && ok;

    fg::FrameGraphPlanCache cache(limits());
    fg::CompileDesc desc;
    desc.key.configuration = 1;
    desc.key.generation = 3;
    const auto first = cache.get(graph, desc);
    ok = expect(first.has_value() && first.value()->valid() && cache.cached(),
                "the first get compiles and caches") &&
         ok;
    if (!first) {
        return false;
    }
    const fg::CompiledFrameGraph* first_plan = first.value();
    const auto second = cache.get(graph, desc);
    ok = expect(second.has_value() && second.value() == first_plan,
                "a matching key returns the cached plan") &&
         ok;
    desc.key.configuration = 2;
    const auto third = cache.get(graph, desc);
    ok = expect(third.has_value() && third.value() == first_plan &&
                    third.value()->key().configuration == 2,
                "a changed key recompiles in place") &&
         ok;
    cache.invalidate();
    ok = expect(!cache.cached(), "invalidate forces the next get to compile") && ok;

    // Capacity checks at compile: a plan too small for the graph fails without allocating.
    fg::CompiledFrameGraph small_plan(fg::FrameGraphLimits{16, 0, 0, 0, 0, 0});
    const auto too_small = small_plan.compile(graph, fg::CompileDesc{});
    ok = expect_error(too_small, fg::FrameGraphErrorCode::CapacityExceeded,
                      "a plan with no pass capacity refuses the graph") &&
         ok;
    fg::CompiledFrameGraph tiny_edges(fg::FrameGraphLimits{16, 16, 16, 16, 0, 16});
    const auto no_edges = tiny_edges.compile(graph, fg::CompileDesc{});
    ok = expect(no_edges.has_value(), "a graph without edges compiles with zero edge capacity") &&
         ok;

    // A data edge overflows a zero-edge plan and is reported as CapacityExceeded with the pass.
    fg::FrameGraph edge_graph(limits());
    const fg::ResourceId out_a = *edge_graph.add_resource(
        resource(fg::ResourceKind::PresentTarget, fg::ResourceLifetime::Imported));
    const fg::ResourceId out_b = *edge_graph.add_resource(
        resource(fg::ResourceKind::PresentTarget, fg::ResourceLifetime::Imported));
    fg::ResourceAccess write_a[]{fg::ResourceAccess{out_a, fg::ResourceState::Present}};
    fg::PassDesc edge_first = pass(fg::PassKind::Present, false);
    edge_first.writes = write_a;
    const auto first_id = edge_graph.add_pass(edge_first);
    ok = expect(first_id.has_value(), "the first edge pass is accepted") && ok;
    fg::ResourceAccess read_a[]{fg::ResourceAccess{out_a, fg::ResourceState::ShaderRead}};
    fg::ResourceAccess write_b[]{fg::ResourceAccess{out_b, fg::ResourceState::Present}};
    fg::PassDesc edge_second = pass(fg::PassKind::Present, false);
    edge_second.reads = read_a;
    edge_second.writes = write_b;
    const auto second_id = edge_graph.add_pass(edge_second);
    ok = expect(second_id.has_value(), "the second edge pass is accepted") && ok;
    const auto overflow = tiny_edges.compile(edge_graph, fg::CompileDesc{});
    ok = expect_error(overflow, fg::FrameGraphErrorCode::CapacityExceeded,
                      "a plan with too few edges reports CapacityExceeded") &&
         ok;
    return ok;
}

} // namespace

int main() {
    bool ok = true;
    ok = test_explicit_edges_and_war_waw() && ok;
    ok = test_cycle_detection() && ok;
    ok = test_queue_resolution_and_persistent_roots() && ok;
    ok = test_plan_cache_and_capacity() && ok;
    if (!ok) {
        return 1;
    }
    tessera::testing::out() << "frame_graph_order: ok\n";
    return 0;
}

// SPDX-License-Identifier: MIT
//
// RHI 1.28 draw 3D (ADR-099 section 4.3, rules 1-5) on the null backend: the capability set, the
// recorded command stream of a depth + MSAA-4 indexed sequence, and one rejection pin per rule.
// The default null device answers all-false and refuses every 3D request - pinning that is what
// keeps "capability-false" from ever becoming a silent success on a backend without 3D yet.

#include "tessera/rendering/null/null_device.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cstdint>
#include <stdexcept>
#include <vector>

namespace {

using namespace tessera::rendering;

int fail(int code, const char* message) {
    tessera::testing::err() << message << '\n';
    return code;
}

template<typename F> bool throws_invalid(F&& fn) {
    try {
        fn();
    } catch (const std::invalid_argument&) {
        return true;
    } catch (...) {
        return false;
    }
    return false;
}

template<typename F> bool throws_runtime(F&& fn) {
    try {
        fn();
    } catch (const std::runtime_error&) {
        return true;
    } catch (...) {
        return false;
    }
    return false;
}

// A depth+MSAA4 target descriptor, the shape the viewer records (section 3 of the design).
rhi::RenderTargetDesc depth_msaa_desc(float clear = 1.0f) {
    rhi::RenderTargetDesc desc;
    desc.extent = {32, 32};
    desc.sample_count = 4;
    desc.depth_attachment = true;
    desc.depth_clear = clear;
    desc.load_op = rhi::LoadOp::Clear;
    return desc;
}

} // namespace

int main() {
    // --- Capability pins: the default device is all-false; the opt-in 3D device is all-true ----
    const auto plain = null::create_null_device(rhi::DeviceDesc{});
    const rhi::Draw3dCapabilities plain_caps = plain->draw3d_capabilities();
    if (plain_caps.depth_attachment || plain_caps.indexed_draw || plain_caps.depth_with_msaa4 ||
        plain_caps.uint32_indices) {
        return fail(1, "the default null device must report all-false draw3d capabilities");
    }
    // Rule 1 capability half: a depth target or a depth pipeline is refused (runtime_error),
    // never silently accepted - the same refusal a pre-1.28 backend gives (1.27 precedent).
    if (!throws_runtime([&] { (void)plain->create_render_target(depth_msaa_desc()); })) {
        return fail(2, "the default null device must refuse a depth render target");
    }
    rhi::PipelineDesc depth_pipeline_desc;
    depth_pipeline_desc.depth = rhi::DepthState{true, true, rhi::CompareOp::Less};
    if (!throws_runtime([&] { (void)plain->create_pipeline(depth_pipeline_desc); })) {
        return fail(3, "the default null device must refuse a depth pipeline");
    }
    const auto plain_commands = plain->create_command_list();
    const auto plain_index = plain->create_buffer(rhi::BufferDesc{24, rhi::BufferUsage::Index});
    if (!throws_runtime(
            [&] { plain_commands->bind_index_buffer(*plain_index, rhi::IndexType::UInt32); }) ||
        !throws_runtime([&] { plain_commands->draw_indexed(6); })) {
        return fail(4, "the default null device must refuse indexed draws");
    }
    // A color-only pipeline with no depth state is still accepted on the all-false device.
    if (plain->create_pipeline(rhi::PipelineDesc{}) == nullptr) {
        return fail(5, "the default null device must keep accepting 2D pipelines");
    }

    // --- The 3D device: all-true, depth targets accepted, has_depth recorded -------------------
    const auto device = null::create_null_3d_device(rhi::DeviceDesc{});
    const rhi::Draw3dCapabilities caps = device->draw3d_capabilities();
    if (!caps.depth_attachment || !caps.indexed_draw || !caps.depth_with_msaa4 ||
        !caps.uint32_indices) {
        return fail(6, "the null 3D device must report all-true draw3d capabilities");
    }
    if (device->supports_compute()) {
        return fail(7, "the null 3D device must not claim compute (opt-ins stay separate)");
    }

    const rhi::RenderTargetDesc msaa_desc = depth_msaa_desc();
    const auto target = device->create_render_target(msaa_desc);
    if (!target->has_depth() || target->sample_count() != 4) {
        return fail(8, "the MSAA4 depth target must report has_depth and sample_count 4");
    }
    const auto plain_target = device->create_render_target(rhi::RenderTargetDesc{{32, 32}});
    if (plain_target->has_depth()) {
        return fail(9, "a default target must not report depth");
    }
    // Rule 5 range half: a clear outside [0, 1] is invalid_argument before support is consulted.
    if (!throws_invalid([&] { (void)device->create_render_target(depth_msaa_desc(1.5f)); }) ||
        !throws_invalid([&] { (void)device->create_render_target(depth_msaa_desc(-0.25f)); })) {
        return fail(10, "depth_clear outside [0, 1] must be rejected");
    }

    // --- Resources: smallest index 0 (UInt32), vertex buffer bound for rule 3 ------------------
    const std::uint32_t indices[6] = {0, 1, 2, 2, 1, 3};
    const auto index_buffer =
        device->create_buffer(rhi::BufferDesc{sizeof(indices), rhi::BufferUsage::Index});
    index_buffer->write(indices, sizeof(indices));
    const auto vertex_buffer = device->create_buffer(rhi::BufferDesc{96, rhi::BufferUsage::Vertex});
    const auto storage_buffer =
        device->create_buffer(rhi::BufferDesc{64, rhi::BufferUsage::Storage});

    rhi::PipelineDesc opaque_desc;
    opaque_desc.sample_count = 4;
    opaque_desc.depth = rhi::DepthState{true, true, rhi::CompareOp::Less};
    opaque_desc.storage_buffer = true;
    const auto opaque = device->create_pipeline(opaque_desc);
    rhi::PipelineDesc blend_desc = opaque_desc;
    blend_desc.depth.write = false; // blend: test on, write off (the viewer's second pipeline)
    const auto blend = device->create_pipeline(blend_desc);

    // --- The recorded stream: pass -> pipeline -> storage -> vertex -> index -> 2 draws ---------
    const auto commands = device->create_command_list();
    auto* null_commands = dynamic_cast<null::NullCommandList*>(commands.get());
    if (null_commands == nullptr) {
        return fail(11, "unexpected command list type");
    }
    commands->begin_render_pass(*target, msaa_desc);
    commands->bind_pipeline(*opaque);
    commands->bind_storage_buffer(1, *storage_buffer);
    commands->bind_vertex_buffer(*vertex_buffer);
    commands->bind_index_buffer(*index_buffer, rhi::IndexType::UInt32);
    commands->draw_indexed(3, 0, 0);
    commands->bind_pipeline(*blend);
    commands->draw_indexed(3, 3, 0);
    commands->end_render_pass();
    commands->submit();

    const null::NullCommandStats& stats = null_commands->stats();
    if (stats.index_buffer_binds != 1 || stats.indexed_draws != 2 ||
        stats.indexed_draw_records.size() != 2 || !stats.last_pass_has_depth) {
        return fail(12, "indexed draws were not recorded with the pass depth state");
    }
    const null::NullIndexedDrawRecord& first = stats.indexed_draw_records.front();
    const null::NullIndexedDrawRecord& second = stats.indexed_draw_records.back();
    if (first.index_count != 3 || first.first_index != 0 || !first.depth.test ||
        !first.depth.write || second.first_index != 3 || !second.depth.test || second.depth.write) {
        return fail(13, "indexed draw records mismatch (opaque before blend, depth state)");
    }
    // The order log pins opaque-before-blend exactly as recorded.
    const std::vector<null::NullCommandKind> expected_order = {
        null::NullCommandKind::BeginRenderPass,
        null::NullCommandKind::BindPipeline,
        null::NullCommandKind::BindStorageBuffer,
        null::NullCommandKind::BindIndexBuffer,
        null::NullCommandKind::DrawIndexed,
        null::NullCommandKind::BindPipeline,
        null::NullCommandKind::DrawIndexed,
        null::NullCommandKind::EndRenderPass,
        null::NullCommandKind::Submit};
    if (stats.command_order != expected_order) {
        return fail(14, "command order mismatch for the indexed sequence");
    }

    // --- Rule 3 rejections: no index buffer, past the end, odd buffer, wrong usage --------------
    const auto no_index = device->create_command_list();
    no_index->begin_render_pass(*target, msaa_desc);
    no_index->bind_pipeline(*opaque);
    no_index->bind_vertex_buffer(*vertex_buffer);
    if (!throws_invalid([&] { no_index->draw_indexed(3); })) {
        return fail(15, "draw_indexed without an index buffer must be rejected");
    }
    no_index->end_render_pass();

    const auto short_buffer = device->create_buffer(rhi::BufferDesc{10, rhi::BufferUsage::Index});
    if (!throws_invalid(
            [&] { commands->bind_index_buffer(*short_buffer, rhi::IndexType::UInt32); })) {
        return fail(16, "an index buffer not a multiple of the index size must be rejected");
    }
    if (!throws_invalid(
            [&] { commands->bind_index_buffer(*vertex_buffer, rhi::IndexType::UInt32); })) {
        return fail(17, "a non-Index buffer must be rejected by bind_index_buffer");
    }
    if (!throws_invalid([&] { commands->draw_indexed(6, 3); })) {
        return fail(18, "first_index + index_count past the buffer must be rejected");
    }

    // --- Rule 3 vertex half: no vertex buffer bound, vertex_offset below vertex 0 ----------------
    const auto no_vertex = device->create_command_list();
    no_vertex->begin_render_pass(*target, msaa_desc);
    no_vertex->bind_pipeline(*opaque);
    no_vertex->bind_index_buffer(*index_buffer, rhi::IndexType::UInt32);
    if (!throws_invalid([&] { no_vertex->draw_indexed(3); })) {
        return fail(19, "draw_indexed without a vertex buffer must be rejected");
    }
    no_vertex->end_render_pass();

    const std::uint32_t offset_indices[3] = {2, 3, 4};
    const auto offset_buffer =
        device->create_buffer(rhi::BufferDesc{sizeof(offset_indices), rhi::BufferUsage::Index});
    offset_buffer->write(offset_indices, sizeof(offset_indices));
    const auto offset_commands = device->create_command_list();
    offset_commands->begin_render_pass(*target, msaa_desc);
    offset_commands->bind_pipeline(*opaque);
    offset_commands->bind_vertex_buffer(*vertex_buffer);
    offset_commands->bind_index_buffer(*offset_buffer, rhi::IndexType::UInt32);
    offset_commands->draw_indexed(3, 0, -2); // smallest index 2 minus 2 lands on vertex 0: valid
    if (!throws_invalid([&] { offset_commands->draw_indexed(3, 0, -3); })) {
        return fail(20, "a vertex_offset below vertex 0 must be rejected");
    }
    offset_commands->end_render_pass();

    // --- Rule 2: a depth pipeline into a color-only pass; a 2D pipeline into a depth pass is ok --
    const auto color_commands = device->create_command_list();
    const auto color_target = device->create_render_target(rhi::RenderTargetDesc{{32, 32}});
    rhi::RenderTargetDesc color_desc;
    color_desc.extent = {32, 32};
    color_desc.sample_count = 4;
    // A 1-sample color target cannot take the 4-sample opaque pipeline, so this block uses a
    // dedicated 4-sample pipeline into the 1-sample color target instead.
    rhi::PipelineDesc color_pipeline_desc;
    color_pipeline_desc.depth = rhi::DepthState{true, true, rhi::CompareOp::Less};
    const auto depth1 = device->create_pipeline(color_pipeline_desc);
    color_commands->begin_render_pass(*color_target, rhi::RenderTargetDesc{{32, 32}});
    color_commands->bind_pipeline(*depth1);
    color_commands->bind_vertex_buffer(*vertex_buffer);
    color_commands->bind_index_buffer(*index_buffer, rhi::IndexType::UInt32);
    if (!throws_invalid([&] { color_commands->draw_indexed(3); })) {
        return fail(21, "a depth pipeline into a target without depth must be rejected");
    }
    color_commands->end_render_pass();

    // --- Rule 4: LineList needs an even count (draw and draw_indexed) ----------------------------
    rhi::PipelineDesc line_desc = opaque_desc;
    line_desc.topology = rhi::PrimitiveTopology::LineList;
    const auto lines = device->create_pipeline(line_desc);
    const auto line_commands = device->create_command_list();
    line_commands->begin_render_pass(*target, msaa_desc);
    line_commands->bind_pipeline(*lines);
    line_commands->bind_vertex_buffer(*vertex_buffer);
    line_commands->bind_index_buffer(*index_buffer, rhi::IndexType::UInt32);
    if (!throws_invalid([&] { line_commands->draw_indexed(3); })) {
        return fail(22, "an odd LineList draw_indexed must be rejected");
    }
    line_commands->draw_indexed(4);
    line_commands->end_render_pass();

    // --- Rule 5 pass half: LoadOp::Load is not valid for depth -----------------------------------
    const auto load_commands = device->create_command_list();
    rhi::RenderTargetDesc load_desc = msaa_desc;
    load_desc.load_op = rhi::LoadOp::Load;
    if (!throws_invalid([&] { load_commands->begin_render_pass(*target, load_desc); })) {
        return fail(23, "LoadOp::Load on a depth target must be rejected");
    }

    // --- Format/type pins: helpers and the appended enumerators ----------------------------------
    if (!rhi::is_valid_depth_clear(0.0f) || !rhi::is_valid_depth_clear(1.0f) ||
        rhi::is_valid_depth_clear(1.0001f) || rhi::is_valid_depth_clear(-0.0001f)) {
        return fail(24, "is_valid_depth_clear does not pin [0, 1]");
    }
    if (rhi::index_type_bytes(rhi::IndexType::UInt16) != 2 ||
        rhi::index_type_bytes(rhi::IndexType::UInt32) != 4 || !rhi::indexed_draw_fits(6, 0, 6) ||
        rhi::indexed_draw_fits(6, 1, 6) || !rhi::depth_state_fits_pass(rhi::DepthState{}, false) ||
        !rhi::depth_state_fits_pass(rhi::DepthState{true, false, rhi::CompareOp::Less}, true) ||
        rhi::depth_state_fits_pass(rhi::DepthState{true, false, rhi::CompareOp::Less}, false) ||
        !rhi::valid_vertex_offset(-2, 2) || rhi::valid_vertex_offset(-3, 2)) {
        return fail(25, "draw3d helper predicates mismatch");
    }
    // Defaults pin the pre-1.28 behaviour: aggregates compiled before keep compiling unchanged.
    const rhi::PipelineDesc defaults;
    if (defaults.depth.test || defaults.depth.write ||
        defaults.depth.compare != rhi::CompareOp::Less ||
        defaults.cull != static_cast<rhi::CullMode>(0) ||
        defaults.front_face != rhi::FrontFace::CounterClockwise ||
        defaults.topology != rhi::PrimitiveTopology::TriangleList) {
        return fail(26, "PipelineDesc 3D defaults changed");
    }
    const rhi::RenderTargetDesc target_defaults;
    if (target_defaults.depth_attachment || target_defaults.depth_clear != 1.0f) {
        return fail(27, "RenderTargetDesc depth defaults changed");
    }
    if (static_cast<std::uint8_t>(rhi::TextureFormat::Depth32Float) != 5 ||
        static_cast<std::uint8_t>(rhi::MemoryCategory::Model3D) != 11 ||
        rhi::kMemoryCategoryCount != 12) {
        return fail(28, "appended enumerator values changed (ABI pin)");
    }

    tessera::testing::out() << "draw3d_null: ok\n";
    return 0;
}

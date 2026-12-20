// SPDX-License-Identifier: MIT
//
// Draw recording (ADR-099 slice 4, docs/design/viewer3d.md section 3): per-batch pipeline bind,
// buffer/texture binds, push constants, indexed draw. Opaque and Mask items in table order with
// depth test+write; BLEND items after, back-to-front by item-centre view-space distance, depth
// test without write. Pure recording: no allocation after warm-up, no wall clock.

#include "tessera/ui/viewer3d/viewer_renderer.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <vector>

namespace tessera::ui::viewer3d {

namespace rhi = tessera::rendering::rhi;

namespace {

// The shader_ids `make_program_desc` names (slice-4 manifest entries; slice 6 resolves these same
// ids from TSX). Vulkan resolves them against its compiled SPIR-V only in a backend-owned TU that
// fills the words beside these portable fields; a null device consumes them structurally.
constexpr std::string_view kViewer3dUnlitShaderId = "viewer3d_unlit";
constexpr std::string_view kViewer3dPbrShaderId = "viewer3d_pbr";

// One draw's push constants: composed view-projection + draw world matrix = 128 bytes, the
// manifest limit. The material record index rides a per-vertex UInt attribute (location 3, the
// same value for every vertex of a draw) rather than push constants.

// The one 32B layout slice-1 defines (pos Float3 at 0, normal Float3 at 12, uv Float2 at 24)
// plus the material index the upload stamps per draw (location 3), shared by both viewer
// programs. Static: the attributes outlive any single draw call.
constexpr rhi::VertexAttribute kViewerAttributes[] = {
    {0, 0, rhi::VertexFormat::Float3},
    {1, 12, rhi::VertexFormat::Float3},
    {2, 24, rhi::VertexFormat::Float2},
    {3, 32, rhi::VertexFormat::UInt},
};

// Item-centre view-space distance under `view_projection`: the third row of the matrix dotted
// with the homogeneous centre (column-major m[col*4+row]; row 2 is the view-space depth axis).
[[nodiscard]] float view_depth_of(const Mat4& view_projection, const DrawItem& draw) noexcept {
    const float* m = view_projection.m.data();
    const Vec3& c = draw.bounds_center;
    return m[2] * c.x + m[6] * c.y + m[10] * c.z + m[14];
}

} // namespace

rhi::PipelineDesc viewer_program_desc(bool unlit, bool depth_write) {
    // Programs are seam data, not backend calls (the brief's no-RHI-extension rule): the portable
    // fields only (vertex layout, shader_id, sets, depth, cull, topology). A Vulkan-owned TU fills
    // the words beside these (`viewer3d_pipeline_desc` under `include/tessera/rendering/vulkan/`,
    // which links the embedded SPIR-V by shader_id); a null device consumes them structurally, like
    // the slice-3 draw3d_null_tests.
    rhi::PipelineDesc desc;
    desc.vertex_layout.stride = 36;
    desc.vertex_layout.attributes = kViewerAttributes;
    desc.vertex_layout.attribute_count = 4;
    desc.color_format = rhi::TextureFormat::R8G8B8A8Unorm;
    desc.push_constant_size = 128;
    desc.sample_count = 1;
    desc.shader_id = unlit ? kViewer3dUnlitShaderId : kViewer3dPbrShaderId;
    desc.texture_array = true;
    desc.storage_buffer = true;
    desc.depth = rhi::DepthState{true, depth_write, rhi::CompareOp::Less};
    desc.cull = rhi::CullMode::Back;
    desc.front_face = rhi::FrontFace::CounterClockwise;
    desc.topology = rhi::PrimitiveTopology::TriangleList;
    return desc;
}

void ViewerRenderer::sort_batches(const ViewerUpload& upload, const Model& model,
                                  const Mat4& view_projection) {
    sorted_.clear();
    blend_scratch_.clear();
    if (sorted_.capacity() < upload.draws().size()) {
        sorted_.reserve(upload.draws().size());
    }
    if (blend_scratch_.capacity() < upload.draws().size()) {
        blend_scratch_.reserve(upload.draws().size());
    }
    // Opaque and Mask first, in table order (stable for a clean frame).
    for (const ViewerDrawBatch& batch : upload.draws()) {
        if (!batch.blend) {
            sorted_.push_back(&batch);
        }
    }
    // BLEND late, back-to-front by centre view-space distance under this frame's camera. The
    // distances live in renderer-owned scratch: `upload` is const and is never mutated.
    for (const ViewerDrawBatch& batch : upload.draws()) {
        if (batch.blend) {
            const DrawItem& draw = model.draws[batch.draw_index];
            blend_scratch_.emplace_back(view_depth_of(view_projection, draw), &batch);
        }
    }
    std::sort(blend_scratch_.begin(), blend_scratch_.end(),
              [](const auto& a, const auto& b) { return a.first > b.first; });
    for (const auto& entry : blend_scratch_) {
        sorted_.push_back(entry.second);
    }
}

std::expected<void, ui::boundary::Error>
ViewerRenderer::draw_into(rhi::CommandList& commands, const ViewerUpload& upload,
                          const Model& model, const Mat4& view_projection,
                          const rhi::Pipeline& unlit_opaque, const rhi::Pipeline& unlit_depth_read,
                          const rhi::Pipeline& pbr_opaque, const rhi::Pipeline& pbr_depth_read) {
    if (upload.empty()) {
        ui::boundary::Error error;
        error.code = "TESSERA_VIEWER_EMPTY_UPLOAD";
        error.message = "draw called on an empty upload";
        error.kind = ui::boundary::ErrorClass::Recoverable;
        return std::unexpected(error);
    }
    const rhi::Draw3dCapabilities caps = device_.draw3d_capabilities();
    if (!caps.depth_attachment || !caps.indexed_draw ||
        (upload.index_type() == rhi::IndexType::UInt32 && !caps.uint32_indices)) {
        ui::boundary::Error error;
        error.code = "TESSERA_VIEWER_NO_DRAW3D";
        error.message = "draw3d_capabilities() does not cover this upload";
        error.kind = ui::boundary::ErrorClass::Recoverable;
        return std::unexpected(error);
    }
    sort_batches(upload, model, view_projection);

    // Depth write follows the alpha mode: opaque and mask write, BLEND only tests. Blend-mode
    // follows the batch, not the program: BLEND batches draw with Alpha blending.
    const std::vector<const rhi::Texture*>& textures = upload.texture_views();
    // Set 0 is statically used by both programs, so it is bound on every draw: the full
    // upload list on the array path (the set is one device-owned set rewritten per bind, so
    // rebinding per draw records no allocation), the batch's own image on the fallback path
    // (an untextured batch samples the upload's trailing white texture, so the slot is never
    // empty there either).
    const bool use_array = device_.texture_array_capacity() > 0;
    for (const ViewerDrawBatch* batch : sorted_) {
        const DrawItem& draw = model.draws[batch->draw_index];
        const rhi::Pipeline& unlit_pipeline = batch->blend ? unlit_depth_read : unlit_opaque;
        const rhi::Pipeline& pbr_pipeline = batch->blend ? pbr_depth_read : pbr_opaque;
        const rhi::Pipeline& pipeline = batch->unlit ? unlit_pipeline : pbr_pipeline;
        commands.bind_pipeline(pipeline);
        commands.bind_vertex_buffer(upload.vertex_buffer());
        commands.bind_index_buffer(upload.index_buffer(), upload.index_type());
        commands.bind_storage_buffer(1, upload.material_buffer());
        if (use_array) {
            // The array set is one device-owned set: rebinding the same full list per draw
            // records no allocation, and set 0 stays bound under every pipeline.
            commands.bind_texture_array(0, textures);
        } else if (batch->texture_index >= 0 &&
                   static_cast<std::size_t>(batch->texture_index) < textures.size() &&
                   textures[static_cast<std::size_t>(batch->texture_index)] != nullptr) {
            commands.bind_texture(0, *textures[static_cast<std::size_t>(batch->texture_index)]);
        }
        struct PushBlock {
            float view_projection[16];
            float world[16];
        } push{};
        std::memcpy(push.view_projection, view_projection.m.data(), sizeof(push.view_projection));
        std::memcpy(push.world, draw.world.m.data(), sizeof(push.world));
        commands.push_constants(&push, sizeof(push));
        commands.draw_indexed(batch->index_count, batch->index_offset,
                              static_cast<std::int32_t>(batch->vertex_offset));
    }
    return {};
}

} // namespace tessera::ui::viewer3d

// SPDX-License-Identifier: MIT
//
// The viewer renderer (ADR-099, docs/design/viewer3d.md section 3, slice 4): uploads one
// loaded `viewer3d::Model` to GPU buffers and records indexed draws for it. One renderer owns
// exactly one upload; destroying it releases every buffer it created. It is a thin, explicit
// wrapper over the RHI public seam (no backend headers, no loader changes):
//
// * vertex buffer: one tightly packed copy of `Model::vertices` (`BufferUsage::Vertex`);
// * index buffer: `UInt16` when every flattened index fits (the section-3 slice-4 choice),
//   else `UInt32`; `IndexType` then gates `bind_index_buffer`/`draw_indexed` exactly;
// * material storage buffer: record 0 is the frame record (reserved today), records 1..N are
//   the model's materials in table order (`BufferUsage::Storage`);
// * textures: one `Texture` per decoded image, in `Model::images` order, referenced by the
//   material records' base indices; no mipmaps in V1 slice 4 (`levels` stays 1).
//
// Blend ordering (section 3): Opaque and Mask items draw first in table order with depth
// test+write; BLEND items draw after, back-to-front by item-center view-space distance, with
// depth test but no write. The renderer pre-sorts the item order per camera at draw time into
// renderer-owned scratch (no per-frame allocation after warm-up: the scratch is sized once and
// reused). A Mask material carries its alpha_cutoff in the record, but the fragment stages do not
// discard on it yet: a SPIR-V `discard` needs shaderDemoteToHelperInvocation, which the Vulkan
// device does not enable (the same policy as the 2D shaders' AA paths).
//
// Capability gating: `ViewerRenderer::upload` returns an error when
// `device.draw3d_capabilities()` does not answer all of `depth_attachment`, `indexed_draw`
// and (`uint32_indices` when any index needs it); drawing without the storage-buffer or the
// texture-array set refuses with the backend's refusal (the programs declare both). A default
// null device answers all-false, so a renderer created on it reports the refusal — structural
// tests assert the recorded stream and the refusals without a GPU.

#pragma once

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/ui/boundary/error.hpp"
#include "tessera/ui/viewer3d/camera.hpp"
#include "tessera/ui/viewer3d/model.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::viewer3d {

namespace rhi = tessera::rendering::rhi;

// One frame's draw work, pre-sorted at draw time (section 3): opaque draws first in table
// order, then BLEND draws back-to-front. Upload-order ranges (the staging in viewer_upload.cpp
// packs each draw's vertices contiguously, so `vertex_offset`/`index_offset` are upload offsets,
// not the model's): `vertex_offset` is the first staged vertex, `draw_indexed` reads
// [index_offset, index_offset + index_count) with vertex_base = vertex_offset.
struct ViewerDrawBatch {
    std::uint32_t draw_index = 0; // index into Model::draws (the caller's model)
    std::uint32_t vertex_offset = 0;
    std::uint32_t index_offset = 0;
    std::uint32_t index_count = 0;
    bool unlit = false; // material.unlit: unlit program, else PBR
    bool blend = false; // material.alpha_mode == Blend: no depth write, sorted late
    bool mask = false;  // material.alpha_mode == Mask (record carries its alpha_cutoff)
    // The image-table slot this draw samples on the one-set-per-texture fallback path
    // (a backend without array capacity), or -1 when the material names no uploaded image.
    std::int32_t texture_index = -1;
};

// One material record as the fragment stages read it (set 1, binding 0), five vec4s. Record 0
// is the frame record (reserved, zeroes) so program indexing and model material indexing differ
// by exactly one - a draw of material m reads record (1 + m).
struct ViewerMaterialRecord {
    float base_color[4] = {1.0F, 1.0F, 1.0F, 1.0F};
    float params[4] = {1.0F, 1.0F, 0.5F,
                       1.0F}; // metallic, roughness, alpha_cutoff, emissive_strength
    float emissive[4] = {};   // emissive rgb, unused slot
    float tex[4] = {-1.0F, 0.0F, 0.0F, 1.0F};   // base index (or -1), uv offset.xy
    float tex2[4] = {1.0F, 1.0F, -1.0F, -1.0F}; // uv scale.xy, mr index, emissive index
};

static_assert(sizeof(ViewerMaterialRecord) == 80);

// The error codes `create` refuses with, before allocating anything.
enum class ViewerUploadError : std::uint8_t {
    EmptyModel,       // the model has no draws: nothing to render
    NoDraw3dSupport,  // the device capability answers false where the upload needs true
    EmptyRange,       // a draw item names an empty vertex or index range
    RangeOutOfBounds, // a draw item's ranges do not lie inside the shared arrays
    IndexOverflow,    // an index does not fit UInt16 in a model that otherwise would
    TooManyMaterials, // the material table exceeds kMaxViewerMaterials
    TooManyTextures,  // the decoded image table exceeds kMaxViewerTextures
};

[[nodiscard]] std::string_view to_string(ViewerUploadError error);

// The portable program descriptor both viewer pipelines share (vertex layout, sets, depth, cull,
// topology), with no shader words. A backend that consumes SPIR-V fills them with its own builder
// beside the shaders (`tessera::rendering::vulkan::viewer3d_unlit_pipeline_desc` and
// `viewer3d_pbr_pipeline_desc`); a backend that resolves `shader_id` from a registry can use this
// descriptor directly. The caller passes `depth_write = true` for an opaque/mask program and
// false for the BLEND variant (depth test, no write).
[[nodiscard]] rhi::PipelineDesc viewer_program_desc(bool unlit, bool depth_write);

// At most 4 decoded images per upload (the programs declare 4 sampled images; the renderer
// appends one 1x1 white texture after them, so an upload holds at most 5 textures — see
// `ViewerUpload::textures`).
inline constexpr std::size_t kMaxViewerMaterials = 64;
inline constexpr std::size_t kMaxViewerTextures = 4;

// One uploaded model on one device: vertex/index/storage buffers plus one texture per decoded
// image, in model order. Upload is one-shot per model (no streaming); destruction releases every
// buffer and texture it created. Indexed with `index_type` (UInt16 when every index fit).
class ViewerUpload {
public:
    ViewerUpload() = default;
    ViewerUpload(const ViewerUpload&) = delete;
    ViewerUpload& operator=(const ViewerUpload&) = delete;
    ViewerUpload(ViewerUpload&&) noexcept = default;
    ViewerUpload& operator=(ViewerUpload&&) noexcept = default;
    ~ViewerUpload() = default;

    [[nodiscard]] bool empty() const noexcept {
        return vertices_ == nullptr;
    }
    [[nodiscard]] rhi::IndexType index_type() const noexcept {
        return index_type_;
    }
    [[nodiscard]] std::size_t draw_count() const noexcept {
        return draws_.size();
    }
    [[nodiscard]] const std::vector<ViewerDrawBatch>& draws() const noexcept {
        return draws_;
    }
    [[nodiscard]] std::size_t material_count() const noexcept {
        return material_count_;
    }
    [[nodiscard]] std::size_t texture_count() const noexcept {
        return textures_.size();
    }
    // Total uploaded bytes (vertex + index + storage + textures) for the §9 budget table.
    [[nodiscard]] std::size_t upload_bytes() const noexcept {
        return upload_bytes_;
    }

    [[nodiscard]] const rhi::Buffer& vertex_buffer() const noexcept {
        return *vertices_;
    }
    [[nodiscard]] const rhi::Buffer& index_buffer() const noexcept {
        return *indices_;
    }
    [[nodiscard]] const rhi::Buffer& material_buffer() const noexcept {
        return *materials_;
    }
    // The uploaded textures in `Model::images` order, followed by the renderer's white fallback
    // (at most kMaxViewerTextures + 1). Cached at upload time so recording a frame allocates
    // nothing. A null device keeps none (records the binds instead), which structural tests assert.
    [[nodiscard]] const std::vector<const rhi::Texture*>& texture_views() const noexcept {
        return views_;
    }

private:
    friend class ViewerRenderer;

    std::unique_ptr<rhi::Buffer> vertices_;
    std::unique_ptr<rhi::Buffer> indices_;
    std::unique_ptr<rhi::Buffer> materials_;
    std::vector<std::unique_ptr<rhi::Texture>> textures_;
    std::vector<const rhi::Texture*> views_;
    std::vector<ViewerDrawBatch> draws_;
    std::size_t material_count_ = 0;
    std::size_t upload_bytes_ = 0;
    rhi::IndexType index_type_ = rhi::IndexType::UInt32;
};

class ViewerRenderer {
public:
    explicit ViewerRenderer(rhi::Device& device)
        : device_(device) {}

    ViewerRenderer(const ViewerRenderer&) = delete;
    ViewerRenderer& operator=(const ViewerRenderer&) = delete;

    // One-shot upload of `model` (section 3): validates ranges first (empty/out-of-bounds), then
    // the capability the draw path needs, then the table caps, and only then allocates. On any
    // error the device holds nothing new (validate-before-allocate). UInt16 is chosen when every
    // flattened index value fits — derive it from the VALUES, then re-derive the
    // smallest-index validation slice 3 requires per draw (never bypass).
    [[nodiscard]] std::expected<ViewerUpload, ViewerUploadError> upload(const Model& model);

    // Records one model's draws into `commands` (the caller owns the pass): for each batch in
    // draw order, binds the pipeline variant (unlit/PBR x depth-write on/off), the three buffers
    // and the texture set, pushes view-projection + world + material index, then `draw_indexed`.
    // Viewport and scissor are the caller's; the pass target must carry depth (rule 2, enforced
    // by the backend at draw time). Pure recording: pipelines are recorded as the caller passes
    // them (`draw`), no allocation, no wall clock.
    [[nodiscard]] std::expected<void, ui::boundary::Error>
    draw_into(rhi::CommandList& commands, const ViewerUpload& upload, const Model& model,
              const Mat4& view_projection, const rhi::Pipeline& unlit_opaque,
              const rhi::Pipeline& unlit_depth_read, const rhi::Pipeline& pbr_opaque,
              const rhi::Pipeline& pbr_depth_read);

    [[nodiscard]] rhi::Device& device() noexcept {
        return device_;
    }

private:
    // Sorts `upload.draws()` into renderer-owned scratch (opaque/Mask in table order, BLEND by
    // descending view-space centre distance under `view_projection`): reused storage, no
    // allocation after the first call that sized it.
    void sort_batches(const ViewerUpload& upload, const Model& model, const Mat4& view_projection);

    rhi::Device& device_;
    std::vector<const ViewerDrawBatch*> sorted_;
    std::vector<std::pair<float, const ViewerDrawBatch*>> blend_scratch_;
};

} // namespace tessera::ui::viewer3d

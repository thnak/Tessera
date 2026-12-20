// SPDX-License-Identifier: MIT
//
// Model upload (ADR-099 slice 4, docs/design/viewer3d.md section 3): one-shot copy of a
// `viewer3d::Model` into vertex/index/storage buffers plus one texture per decoded image.
// Validate-before-allocate: ranges first, then the capability the draw path needs, then the
// table caps - on any error the device holds nothing new.

#include "tessera/ui/viewer3d/viewer_renderer.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <expected>
#include <limits>
#include <memory>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::viewer3d {

namespace rhi = tessera::rendering::rhi;

[[nodiscard]] std::string_view to_string(ViewerUploadError error) {
    switch (error) {
    case ViewerUploadError::EmptyModel:
        return "the model has no draws";
    case ViewerUploadError::NoDraw3dSupport:
        return "the device does not answer draw3d_capabilities() for this upload";
    case ViewerUploadError::EmptyRange:
        return "a draw item names an empty vertex or index range";
    case ViewerUploadError::RangeOutOfBounds:
        return "a draw item's ranges do not lie inside the shared arrays";
    case ViewerUploadError::IndexOverflow:
        return "an index does not fit UInt16";
    case ViewerUploadError::TooManyMaterials:
        return "the material table exceeds the upload cap";
    case ViewerUploadError::TooManyTextures:
        return "the decoded image table exceeds the upload cap";
    }
    return "unknown viewer upload error";
}

// A draw's ranges must be non-empty and lie inside the shared arrays, and every index VALUE named
// by the range must address a vertex (index values are bounds, not offsets: the loader flattens
// global ranges, so a draw may address any vertex, but the staging below indexes the remap table
// by that value and would otherwise read past it).
[[nodiscard]] bool ranges_valid(const Model& model, const DrawItem& draw) noexcept {
    if (draw.vertex_count == 0 || draw.index_count == 0) {
        return false;
    }
    const std::uint64_t vertex_end =
        static_cast<std::uint64_t>(draw.vertex_offset) + draw.vertex_count;
    const std::uint64_t index_end =
        static_cast<std::uint64_t>(draw.index_offset) + draw.index_count;
    if (vertex_end > model.vertices.size() || index_end > model.indices.size()) {
        return false;
    }
    for (std::size_t i = draw.index_offset; i < index_end; ++i) {
        if (model.indices[i] >= model.vertices.size()) {
            return false;
        }
    }
    return true;
}

// The slice-4 UInt16 choice (section 3): every flattened index VALUE fits, so the re-derived
// per-draw smallest-index validation slice 3 requires still holds after the narrowing.
[[nodiscard]] bool indices_fit_uint16(const Model& model) noexcept {
    for (std::uint32_t value : model.indices) {
        if (value > static_cast<std::uint32_t>(std::numeric_limits<std::uint16_t>::max())) {
            return false;
        }
    }
    return true;
}

std::expected<ViewerUpload, ViewerUploadError> ViewerRenderer::upload(const Model& model) {
    ViewerUpload upload;
    if (model.draws.empty()) {
        return std::unexpected(ViewerUploadError::EmptyModel);
    }
    for (const DrawItem& draw : model.draws) {
        if (draw.vertex_count == 0 || draw.index_count == 0) {
            return std::unexpected(ViewerUploadError::EmptyRange);
        }
        if (!ranges_valid(model, draw)) {
            return std::unexpected(ViewerUploadError::RangeOutOfBounds);
        }
    }
    if (model.materials.size() > kMaxViewerMaterials) {
        return std::unexpected(ViewerUploadError::TooManyMaterials);
    }
    if (model.images.size() > kMaxViewerTextures) {
        return std::unexpected(ViewerUploadError::TooManyTextures);
    }
    // Capability before allocation (section 3): the draw path needs depth targets and indexed
    // draws; a model whose values fit UInt16 never needs `uint32_indices`.
    const bool needs_uint32 = !indices_fit_uint16(model);
    const rhi::Draw3dCapabilities caps = device_.draw3d_capabilities();
    if (!caps.depth_attachment || !caps.indexed_draw || (needs_uint32 && !caps.uint32_indices)) {
        return std::unexpected(ViewerUploadError::NoDraw3dSupport);
    }

    // Copy the vertex array with the material record index appended per vertex: the layout
    // the programs read is slice-1 position/normal/uv at offsets 0/12/24 plus the UInt
    // material index at offset 32 (the vertex buffer stride is 36, not `sizeof(Vertex)`).
    // Push constants stay within the 128-byte manifest limit this way. Each staged vertex is
    // appended once (first-draw-wins material, like the loader's own flattening): rebased
    // indices already address staged vertices, so the draw call needs no vertex base.
    // Note: `draw.vertex_offset`/`vertex_count` are hints from the loader, not the upload
    // truth: the staging walks each draw's index list and appends exactly the vertices the
    // indices reference (first index wins on sharing, like the loader's own flattening).
    // Indices arrive rebased to staged positions, so the draw call needs no vertex base,
    // and a draw's staged vertices are contiguous in index order.
    struct UploadVertex {
        Vertex vertex;
        std::uint32_t material = 0;
    };
    static_assert(sizeof(UploadVertex) == 36, "the shader stride is 32B of Vertex plus 4B");
    std::vector<UploadVertex> staged;
    staged.reserve(model.vertices.size());
    std::vector<std::uint32_t> remap(model.vertices.size(),
                                     std::numeric_limits<std::uint32_t>::max());
    std::vector<std::uint32_t> draw_material(model.draws.size(), 0);
    for (std::size_t d = 0; d < model.draws.size(); ++d) {
        const DrawItem& draw = model.draws[d];
        const std::int32_t index = draw.material;
        const std::uint32_t material = index >= 0 ? static_cast<std::uint32_t>(index) : 0U;
        draw_material[d] = material;
        const std::size_t end = draw.index_offset + draw.index_count;
        for (std::size_t i = draw.index_offset; i < end && i < model.indices.size(); ++i) {
            const std::uint32_t v = model.indices[i];
            if (v < remap.size() && remap[v] == std::numeric_limits<std::uint32_t>::max()) {
                remap[v] = static_cast<std::uint32_t>(staged.size());
                staged.push_back({model.vertices[v], material});
            }
        }
    }
    const std::size_t vertex_bytes = staged.size() * sizeof(UploadVertex);
    auto vertices = device_.create_buffer({vertex_bytes, rhi::BufferUsage::Vertex});
    if (!staged.empty()) {
        vertices->write(staged.data(), vertex_bytes);
    }

    // UInt16 when every value fits (narrowed copy), else the verbatim UInt32 array. The
    // staging reorders vertices per draw, so indices are rebased through the remap: rebased
    // indices address staged vertices directly and the draw's vertex base is 0.
    const rhi::IndexType index_type =
        needs_uint32 ? rhi::IndexType::UInt32 : rhi::IndexType::UInt16;
    std::unique_ptr<rhi::Buffer> indices;
    std::size_t index_bytes = 0;
    std::vector<ViewerDrawBatch> batches;
    batches.reserve(model.draws.size());
    {
        std::vector<std::uint32_t> rebased;
        rebased.reserve(model.indices.size());
        for (const DrawItem& draw : model.draws) {
            ViewerDrawBatch batch;
            batch.index_offset = static_cast<std::uint32_t>(rebased.size());
            const std::size_t begin = draw.index_offset;
            const std::size_t end = begin + draw.index_count;
            batch.vertex_offset = 0; // rebased indices already address staged vertices
            for (std::size_t i = begin; i < end && i < model.indices.size(); ++i) {
                const std::uint32_t staged_index = remap[model.indices[i]];
                rebased.push_back(staged_index);
            }
            batch.index_count = static_cast<std::uint32_t>(rebased.size() - batch.index_offset);
            batches.push_back(batch);
        }
        if (index_type == rhi::IndexType::UInt16) {
            std::vector<std::uint16_t> narrowed;
            narrowed.reserve(rebased.size());
            for (std::uint32_t value : rebased) {
                narrowed.push_back(static_cast<std::uint16_t>(value));
            }
            index_bytes = narrowed.size() * sizeof(std::uint16_t);
            indices = device_.create_buffer({index_bytes, rhi::BufferUsage::Index});
            indices->write(narrowed.data(), index_bytes);
        } else {
            index_bytes = rebased.size() * sizeof(std::uint32_t);
            indices = device_.create_buffer({index_bytes, rhi::BufferUsage::Index});
            indices->write(rebased.data(), index_bytes);
        }
    }

    // Material storage buffer: record 0 is the reserved frame record (zeroes); records 1..N are
    // the materials in table order, with texture slots as image-table indices (or -1). A model
    // with no material table still gets one default record 1: a draw with material -1 stamps
    // the UInt attribute 0, which the shaders read as record 1 (never past the buffer).
    std::vector<ViewerMaterialRecord> records(std::max<std::size_t>(model.materials.size(), 1) + 1);
    for (std::size_t i = 0; i < model.materials.size(); ++i) {
        const Material& source = model.materials[i];
        ViewerMaterialRecord& record = records[i + 1];
        for (int k = 0; k < 4; ++k) {
            record.base_color[k] = source.base_color_factor[k];
        }
        record.params[0] = source.metallic_factor;
        record.params[1] = source.roughness_factor;
        record.params[2] = source.alpha_cutoff;
        record.params[3] = source.emissive_strength;
        for (int k = 0; k < 3; ++k) {
            record.emissive[k] = source.emissive_factor[k];
        }
        record.tex[0] = static_cast<float>(source.base_color.image);
        record.tex[1] = source.base_color.transform.offset[0];
        record.tex[2] = source.base_color.transform.offset[1];
        record.tex2[0] = source.base_color.transform.scale[0];
        record.tex2[1] = source.base_color.transform.scale[1];
        record.tex2[2] = static_cast<float>(source.metallic_roughness.image);
        record.tex2[3] = static_cast<float>(source.emissive.image);
        // Normal/occlusion maps are carried in the material table but unread in V1 slice 4
        // (spec section 1, named): tangents are screen-space derived, occlusion unused.
    }
    const std::size_t material_bytes = records.size() * sizeof(ViewerMaterialRecord);
    auto materials = device_.create_buffer({material_bytes, rhi::BufferUsage::Storage});
    materials->write(records.data(), material_bytes);

    // One tightly packed RGBA8 texture per decoded image, in images order, plus one
    // renderer-owned 1x1 white texture (set 0 is statically used by both programs, so an
    // untextured draw needs a bound image too; appending last keeps image-table indices
    // stable). One upload, one owner: destruction releases every buffer and texture it made.
    std::vector<std::unique_ptr<rhi::Texture>> textures;
    textures.reserve(model.images.size() + 1);
    std::size_t texture_bytes = 0;
    for (const DecodedModelImage& image : model.images) {
        rhi::TextureDesc desc;
        desc.extent = {image.width, image.height};
        desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
        desc.pixels = image.rgba.data();
        desc.row_pitch = 0;
        desc.category = rhi::MemoryCategory::Model3D;
        auto texture = device_.create_texture(desc);
        texture_bytes += static_cast<std::size_t>(image.width) * image.height * 4U;
        textures.push_back(std::move(texture));
    }
    constexpr std::uint8_t kWhitePixel[4] = {0xFF, 0xFF, 0xFF, 0xFF};
    rhi::TextureDesc white_desc;
    white_desc.extent = {1, 1};
    white_desc.format = rhi::TextureFormat::R8G8B8A8Unorm;
    white_desc.pixels = kWhitePixel;
    white_desc.category = rhi::MemoryCategory::Model3D;
    auto white = device_.create_texture(white_desc);
    textures.push_back(std::move(white));
    texture_bytes += 4U;

    upload.vertices_ = std::move(vertices);
    upload.indices_ = std::move(indices);
    upload.materials_ = std::move(materials);
    const std::uint32_t white_slot = static_cast<std::uint32_t>(textures.size() - 1);
    upload.draws_.reserve(model.draws.size());
    for (std::size_t i = 0; i < model.draws.size(); ++i) {
        const DrawItem& draw = model.draws[i];
        const Material* material = nullptr;
        if (draw.material >= 0 &&
            static_cast<std::size_t>(draw.material) < model.materials.size()) {
            material = &model.materials[static_cast<std::size_t>(draw.material)];
        }
        ViewerDrawBatch batch = batches[i];
        batch.draw_index = static_cast<std::uint32_t>(i);
        batch.texture_index = static_cast<std::int32_t>(white_slot);
        if (material != nullptr && material->base_color.image >= 0 &&
            static_cast<std::size_t>(material->base_color.image) < model.images.size() &&
            static_cast<std::size_t>(material->base_color.image) < kMaxViewerTextures) {
            batch.texture_index = material->base_color.image;
        }
        batch.unlit = material != nullptr && material->unlit;
        batch.blend = material != nullptr && material->alpha_mode == AlphaMode::Blend;
        batch.mask = material != nullptr && material->alpha_mode == AlphaMode::Mask;
        upload.draws_.push_back(batch);
    }
    upload.textures_ = std::move(textures);
    upload.views_.reserve(upload.textures_.size());
    for (const std::unique_ptr<rhi::Texture>& texture : upload.textures_) {
        upload.views_.push_back(texture.get());
    }
    upload.material_count_ = model.materials.size();
    upload.index_type_ = index_type;
    upload.upload_bytes_ = vertex_bytes + index_bytes + material_bytes + texture_bytes;
    return upload;
}

} // namespace tessera::ui::viewer3d

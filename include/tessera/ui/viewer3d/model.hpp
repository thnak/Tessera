// SPDX-License-Identifier: MIT
//
// CPU-loaded 3D model for the viewer (ADR-099, docs/design/viewer3d.md section 3, slice 1): a flat
// list of draw items over one shared vertex/index array, a material table and decoded images. The
// hierarchy is flattened to world transforms at load, so the renderer (later slices) never walks a
// scene graph. No GPU or parser type appears in this header; the glTF text forms are mapped to the
// plain records below by the loader (gltf_loader.hpp).

#pragma once

#include "tessera/ui/viewer3d/camera.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace tessera::ui::viewer3d {

// One vertex: 8 floats / 32 bytes, the single layout every mesh uses (section 3). Read as floats
// from here on; the loader decodes normalized integers (KHR_mesh_quantization) while building it.
struct Vertex {
    float position[3] = {};
    float normal[3] = {};
    float uv[2] = {};
};

static_assert(sizeof(Vertex) == 32);

enum class AlphaMode : std::uint8_t {
    Opaque,
    Mask,
    Blend,
};

// Folded KHR_texture_transform (section 1.1): identity offset/rotation/scale means "no transform".
struct TextureTransform {
    float offset[2] = {0.0F, 0.0F};
    float rotation = 0.0F; // radians, counterclockwise about the texture center
    float scale[2] = {1.0F, 1.0F};
    std::int32_t texcoord = 0; // UV set the transform applies to (the loader folds only UV0)

    // TextureView defaults its own ==, which is deleted unless this member type compares too.
    [[nodiscard]] bool operator==(const TextureTransform&) const noexcept = default;
};

// One texture slot of a material: an index into Model::images, or kNoTexture. The transform is the
// folded KHR_texture_transform for texcoord 0.
inline constexpr std::int32_t kNoTexture = -1;

struct TextureView {
    std::int32_t image = kNoTexture;
    TextureTransform transform{};

    [[nodiscard]] bool operator==(const TextureView&) const noexcept = default;
};

// PBR-lite metallic-roughness material (section 1): factors with the glTF defaults applied by the
// loader, texture slots, alpha mode and the extension folds (unlit, emissive strength, plus the
// ignored-extension flags the diagnostics name).
struct Material {
    float base_color_factor[4] = {1.0F, 1.0F, 1.0F, 1.0F};
    float metallic_factor = 1.0F;
    float roughness_factor = 1.0F;
    float emissive_factor[3] = {};
    float emissive_strength = 1.0F; // KHR_materials_emissive_strength fold
    float alpha_cutoff = 0.5F;
    AlphaMode alpha_mode = AlphaMode::Opaque;
    bool double_sided = false;
    bool unlit = false; // KHR_materials_unlit
    TextureView base_color{};
    TextureView metallic_roughness{};
    TextureView normal{};
    TextureView occlusion{};
    TextureView emissive{};
};

// A decoded RGBA8 image (top-down, tightly packed), produced by the repository's stb_image path at
// load. Width/height are the decoded size (downscaled at load if over the section 9 per-side cap).
struct DecodedModelImage {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba;
};

// One flattened primitive: a range of the shared arrays plus its world matrix and material.
// material == kNoMaterial means the file named no material (the loader appends one default record,
// so in practice only a model built by hand carries it).
inline constexpr std::int32_t kNoMaterial = -1;

struct DrawItem {
    std::uint32_t vertex_offset = 0; // first vertex in Model::vertices
    std::uint32_t vertex_count = 0;
    std::uint32_t index_offset = 0; // first index in Model::indices
    std::uint32_t index_count = 0;
    std::int32_t material = kNoMaterial;
    Mat4 world = Mat4::identity();
    Vec3 bounds_center{}; // world-space center of this item's positions
    Vec3 bounds_half{};   // world-space half extents (axis-aligned box)
    std::string node_name;
    std::string mesh_name;
};

struct BoundingSphere {
    Vec3 center{};
    float radius = 0.0F;
};

// A flattened static model. Indices are always uint32 in slice 1 (the uint16 path of section 3 is a
// renderer-upload decision in slice 4; see docs/design/viewer3d.md).
struct Model {
    std::vector<Vertex> vertices;
    std::vector<std::uint32_t> indices;
    std::vector<DrawItem> draws;
    std::vector<Material> materials;
    std::vector<DecodedModelImage> images;
    Vec3 bounds_min{};
    Vec3 bounds_max{};
    BoundingSphere sphere{};
    std::string scene_name;
    int scene_index = -1;

    [[nodiscard]] bool empty() const noexcept {
        return draws.empty();
    }
};

} // namespace tessera::ui::viewer3d

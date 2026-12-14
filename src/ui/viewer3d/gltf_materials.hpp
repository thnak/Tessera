// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/viewer3d/gltf_loader.hpp"
#include "tessera/ui/viewer3d/model.hpp"

#include <expected>
#include <vector>

struct cgltf_data;

namespace tessera::ui::viewer3d {

// Decodes every cgltf image that has bytes (bufferView) through the repository stb_image path,
// downscaling by halving past the per-side cap. External-URI images are skipped with a
// diagnostic and map to kNoTexture when referenced.
[[nodiscard]] std::expected<std::vector<DecodedModelImage>, LoadError>
gltf_decode_images(const cgltf_data* data, const LoadLimits& limits,
                   std::vector<Diagnostic>& diagnostics);

// Maps cgltf materials to Model materials. `image_map[i]` is the decoded-image index for cgltf
// image i, or kNoTexture when skipped/undecodable. Appends one shared default material record at
// the end when any primitive names no material (returned via `default_material_index`, else -1);
// diagnostics get NoMaterialDefaulted in that case.
[[nodiscard]] std::expected<std::vector<Material>, LoadError>
gltf_map_materials(const cgltf_data* data, const std::vector<std::int32_t>& image_map,
                   bool primitives_need_default, std::int32_t& default_material_index,
                   std::vector<Diagnostic>& diagnostics);

} // namespace tessera::ui::viewer3d

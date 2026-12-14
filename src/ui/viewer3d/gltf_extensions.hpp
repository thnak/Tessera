// SPDX-License-Identifier: MIT
//
// The section 1.1 extension table as data (docs/design/viewer3d.md): one row per known extension
// name. Supported rows are folded by the flatten pass; ignored rows earn a diagnostic naming the
// extension; rejected rows (compression with no fallback vertex data) fail the load.

#pragma once

#include <cgltf.h>
#include <cstring>

namespace tessera::ui::viewer3d {

struct ExtensionRow {
    const char* name;
    bool supported;
    bool rejected;
};

inline constexpr ExtensionRow kExtensionTable[] = {
    {"KHR_materials_unlit", true, false},     {"KHR_materials_emissive_strength", true, false},
    {"KHR_texture_transform", true, false},   {"KHR_mesh_quantization", true, false},
    {"KHR_lights_punctual", false, false},    {"KHR_materials_ior", false, false},
    {"KHR_materials_specular", false, false}, {"KHR_materials_clearcoat", false, false},
    {"KHR_materials_sheen", false, false},    {"KHR_materials_transmission", false, false},
    {"KHR_materials_volume", false, false},   {"KHR_draco_mesh_compression", false, true},
    {"EXT_meshopt_compression", false, true}, {"KHR_texture_basisu", false, true},
};

[[nodiscard]] inline const ExtensionRow* find_extension(const char* name) noexcept {
    for (const ExtensionRow& row : kExtensionTable) {
        if (std::strcmp(name, row.name) == 0) {
            return &row;
        }
    }
    return nullptr;
}

[[nodiscard]] inline bool extension_is_required(const cgltf_data* data, const char* name) noexcept {
    for (cgltf_size i = 0; i < data->extensions_required_count; ++i) {
        if (std::strcmp(data->extensions_required[i], name) == 0) {
            return true;
        }
    }
    return false;
}

} // namespace tessera::ui::viewer3d

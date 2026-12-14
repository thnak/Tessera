// SPDX-License-Identifier: MIT

#include "gltf_extensions.hpp"
#include "gltf_validate.hpp"
#include "gltf_validate_nodes.hpp"

#include <algorithm>
#include <cgltf.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace tessera::ui::viewer3d {
namespace {

[[nodiscard]] LoadError fail(LoadErrorCode code, const char* detail) {
    return LoadError{code, detail};
}

void add_diagnostic(std::vector<Diagnostic>& diagnostics, DiagnosticCode code,
                    const std::string& detail) {
    for (const Diagnostic& existing : diagnostics) {
        if (existing.code == code && existing.detail == detail) {
            return;
        }
    }
    diagnostics.push_back(Diagnostic{code, detail});
}

// Saturating add/mul for size_t range arithmetic (hostile counts must not wrap).
[[nodiscard]] std::size_t sat_add(std::size_t a, std::size_t b) noexcept {
    const std::size_t result = a + b;
    return result < a ? static_cast<std::size_t>(-1) : result;
}
[[nodiscard]] std::size_t sat_mul(std::size_t a, std::size_t b) noexcept {
    if (a != 0 && b > static_cast<std::size_t>(-1) / a) {
        return static_cast<std::size_t>(-1);
    }
    return a * b;
}

[[nodiscard]] bool finite(float value) noexcept {
    return std::isfinite(value);
}

[[nodiscard]] const char* component_name(cgltf_component_type type) noexcept {
    switch (type) {
    case cgltf_component_type_r_8:
        return "byte";
    case cgltf_component_type_r_8u:
        return "ubyte";
    case cgltf_component_type_r_16:
        return "short";
    case cgltf_component_type_r_16u:
        return "ushort";
    case cgltf_component_type_r_32u:
        return "uint";
    case cgltf_component_type_r_32f:
        return "float";
    case cgltf_component_type_invalid:
    case cgltf_component_type_max_enum:
        break;
    }
    return "invalid";
}

[[nodiscard]] std::expected<void, LoadError>
check_texture_view(const cgltf_texture_view& view, const cgltf_data* data, const char* slot) {
    if (view.texture == nullptr) {
        return {};
    }
    const cgltf_size index = static_cast<cgltf_size>(view.texture - data->textures);
    if (index >= data->textures_count) {
        return std::unexpected(LoadError{LoadErrorCode::Corrupt, slot});
    }
    if (view.texcoord < 0) {
        return std::unexpected(LoadError{LoadErrorCode::Corrupt, slot});
    }
    return {};
}

[[nodiscard]] std::expected<void, LoadError>
check_extensions(const cgltf_data* data, std::vector<Diagnostic>& diagnostics) {
    for (cgltf_size i = 0; i < data->extensions_required_count; ++i) {
        const char* name = data->extensions_required[i];
        const ExtensionRow* row = find_extension(name);
        if (row == nullptr || row->rejected) {
            return std::unexpected(LoadError{LoadErrorCode::UnsupportedExtension, name});
        }
    }
    for (cgltf_size i = 0; i < data->extensions_used_count; ++i) {
        const char* name = data->extensions_used[i];
        const ExtensionRow* row = find_extension(name);
        if (row == nullptr) {
            if (extension_is_required(data, name)) {
                return std::unexpected(LoadError{LoadErrorCode::UnsupportedExtension, name});
            }
            add_diagnostic(diagnostics, DiagnosticCode::UnsupportedExtensionIgnored, name);
            continue;
        }
        if (row->rejected && extension_is_required(data, name)) {
            return std::unexpected(LoadError{LoadErrorCode::UnsupportedExtension, name});
        }
        if (row->rejected) {
            add_diagnostic(diagnostics, DiagnosticCode::UnsupportedExtensionIgnored, name);
        }
    }
    for (cgltf_size i = 0; i < data->materials_count; ++i) {
        const cgltf_material& material = data->materials[i];
        if (material.has_ior) {
            add_diagnostic(diagnostics, DiagnosticCode::UnsupportedExtensionIgnored,
                           "KHR_materials_ior");
        }
        if (material.has_specular) {
            add_diagnostic(diagnostics, DiagnosticCode::UnsupportedExtensionIgnored,
                           "KHR_materials_specular");
        }
        if (material.has_clearcoat) {
            add_diagnostic(diagnostics, DiagnosticCode::UnsupportedExtensionIgnored,
                           "KHR_materials_clearcoat");
        }
        if (material.has_sheen) {
            add_diagnostic(diagnostics, DiagnosticCode::UnsupportedExtensionIgnored,
                           "KHR_materials_sheen");
        }
        if (material.has_transmission) {
            add_diagnostic(diagnostics, DiagnosticCode::UnsupportedExtensionIgnored,
                           "KHR_materials_transmission");
        }
        if (material.has_volume) {
            add_diagnostic(diagnostics, DiagnosticCode::UnsupportedExtensionIgnored,
                           "KHR_materials_volume");
        }
    }
    return {};
}

} // namespace

std::expected<void, LoadError> gltf_validate(const cgltf_data* data, const LoadLimits& limits,
                                             std::vector<Diagnostic>& diagnostics) {
    if (data == nullptr) {
        return std::unexpected(fail(LoadErrorCode::ParseFailed, "null-data"));
    }

    if (static_cast<std::size_t>(data->nodes_count) > limits.max_nodes) {
        return std::unexpected(fail(LoadErrorCode::LimitExceeded, "nodes"));
    }
    if (static_cast<std::size_t>(data->meshes_count) > limits.max_meshes) {
        return std::unexpected(fail(LoadErrorCode::LimitExceeded, "meshes"));
    }
    if (static_cast<std::size_t>(data->textures_count) > limits.max_textures) {
        return std::unexpected(fail(LoadErrorCode::LimitExceeded, "textures"));
    }
    std::size_t primitive_total = 0;
    for (cgltf_size m = 0; m < data->meshes_count; ++m) {
        primitive_total =
            sat_add(primitive_total, static_cast<std::size_t>(data->meshes[m].primitives_count));
        if (primitive_total > limits.max_primitives) {
            return std::unexpected(fail(LoadErrorCode::LimitExceeded, "primitives"));
        }
    }
    std::size_t triangle_total = 0;
    for (cgltf_size m = 0; m < data->meshes_count; ++m) {
        for (cgltf_size p = 0; p < data->meshes[m].primitives_count; ++p) {
            const cgltf_primitive& primitive = data->meshes[m].primitives[p];
            if (primitive.type != cgltf_primitive_type_triangles) {
                return std::unexpected(fail(LoadErrorCode::InvalidGltf, "primitive-type"));
            }
            if (primitive.has_draco_mesh_compression) {
                return std::unexpected(
                    fail(LoadErrorCode::UnsupportedExtension, "KHR_draco_mesh_compression"));
            }
            if (primitive.indices != nullptr) {
                triangle_total =
                    sat_add(triangle_total, static_cast<std::size_t>(primitive.indices->count) / 3);
            } else if (primitive.attributes_count > 0) {
                triangle_total =
                    sat_add(triangle_total,
                            static_cast<std::size_t>(primitive.attributes[0].data->count) / 3);
            }
            if (triangle_total > limits.max_triangles) {
                return std::unexpected(fail(LoadErrorCode::LimitExceeded, "triangles"));
            }
        }
    }

    if (auto checked = check_extensions(data, diagnostics); !checked) {
        return checked;
    }

    for (cgltf_size i = 0; i < data->buffers_count; ++i) {
        const cgltf_buffer& buffer = data->buffers[i];
        if (buffer.data == nullptr && buffer.uri != nullptr) {
            return std::unexpected(fail(LoadErrorCode::MissingBuffer, "external-buffer"));
        }
        if (buffer.data == nullptr && buffer.size > 0) {
            return std::unexpected(fail(LoadErrorCode::MissingBuffer, "unloaded-buffer"));
        }
    }

    for (cgltf_size i = 0; i < data->buffer_views_count; ++i) {
        const cgltf_buffer_view& view = data->buffer_views[i];
        if (view.buffer == nullptr) {
            return std::unexpected(fail(LoadErrorCode::Corrupt, "bufferview-buffer"));
        }
        if (view.has_meshopt_compression) {
            return std::unexpected(
                fail(LoadErrorCode::UnsupportedExtension, "EXT_meshopt_compression"));
        }
        const std::size_t need =
            sat_add(static_cast<std::size_t>(view.offset), static_cast<std::size_t>(view.size));
        if (need > static_cast<std::size_t>(view.buffer->size)) {
            return std::unexpected(fail(LoadErrorCode::Corrupt, "bufferview-overrun"));
        }
        if (view.buffer->data == nullptr && view.size > 0) {
            return std::unexpected(fail(LoadErrorCode::MissingBuffer, "bufferview-data"));
        }
    }

    for (cgltf_size i = 0; i < data->accessors_count; ++i) {
        const cgltf_accessor& accessor = data->accessors[i];
        if (accessor.component_type == cgltf_component_type_invalid ||
            accessor.type == cgltf_type_invalid) {
            return std::unexpected(
                LoadError{LoadErrorCode::Corrupt, component_name(accessor.component_type)});
        }
        if (accessor.is_sparse) {
            add_diagnostic(diagnostics, DiagnosticCode::SparseAccessorsRejected, "sparse-accessor");
            return std::unexpected(fail(LoadErrorCode::InvalidGltf, "sparse-accessor"));
        }
        if (accessor.buffer_view == nullptr) {
            continue;
        }
        const cgltf_buffer_view& view = *accessor.buffer_view;
        const std::size_t element_size =
            static_cast<std::size_t>(cgltf_calc_size(accessor.type, accessor.component_type));
        std::size_t required = element_size;
        if (accessor.count > 1) {
            required = sat_add(sat_mul(static_cast<std::size_t>(accessor.stride),
                                       static_cast<std::size_t>(accessor.count - 1)),
                               element_size);
        }
        required = sat_add(required, static_cast<std::size_t>(accessor.offset));
        if (required > static_cast<std::size_t>(view.size)) {
            return std::unexpected(fail(LoadErrorCode::Corrupt, "accessor-overrun"));
        }
        if (accessor.stride < element_size) {
            return std::unexpected(fail(LoadErrorCode::Corrupt, "accessor-stride"));
        }
    }

    for (cgltf_size m = 0; m < data->meshes_count; ++m) {
        const cgltf_mesh& mesh = data->meshes[m];
        for (cgltf_size p = 0; p < mesh.primitives_count; ++p) {
            const cgltf_primitive& primitive = mesh.primitives[p];
            if (primitive.attributes_count == 0) {
                return std::unexpected(fail(LoadErrorCode::InvalidGltf, "primitive-attributes"));
            }
            const cgltf_size vertex_count = primitive.attributes[0].data->count;
            if (vertex_count == 0) {
                return std::unexpected(fail(LoadErrorCode::InvalidGltf, "primitive-vertices"));
            }
            for (cgltf_size a = 0; a < primitive.attributes_count; ++a) {
                const cgltf_attribute& attribute = primitive.attributes[a];
                if (attribute.data == nullptr || attribute.data->count != vertex_count) {
                    return std::unexpected(fail(LoadErrorCode::Corrupt, "attribute-count"));
                }
                if (attribute.type == cgltf_attribute_type_position &&
                    attribute.data->type != cgltf_type_vec3) {
                    return std::unexpected(fail(LoadErrorCode::InvalidGltf, "position-type"));
                }
                if (attribute.type == cgltf_attribute_type_normal &&
                    attribute.data->type != cgltf_type_vec3) {
                    return std::unexpected(fail(LoadErrorCode::InvalidGltf, "normal-type"));
                }
                if (attribute.type == cgltf_attribute_type_texcoord &&
                    attribute.data->type != cgltf_type_vec2) {
                    return std::unexpected(fail(LoadErrorCode::InvalidGltf, "texcoord-type"));
                }
                if (attribute.type == cgltf_attribute_type_color &&
                    attribute.data->type != cgltf_type_vec3 &&
                    attribute.data->type != cgltf_type_vec4) {
                    return std::unexpected(fail(LoadErrorCode::InvalidGltf, "color-type"));
                }
            }
            if (cgltf_find_accessor(&primitive, cgltf_attribute_type_position, 0) == nullptr) {
                return std::unexpected(fail(LoadErrorCode::InvalidGltf, "position-missing"));
            }
            if (primitive.indices != nullptr) {
                const cgltf_accessor& indices = *primitive.indices;
                if (indices.type != cgltf_type_scalar) {
                    return std::unexpected(fail(LoadErrorCode::InvalidGltf, "index-type"));
                }
                if (indices.component_type != cgltf_component_type_r_8u &&
                    indices.component_type != cgltf_component_type_r_16u &&
                    indices.component_type != cgltf_component_type_r_32u) {
                    return std::unexpected(fail(LoadErrorCode::InvalidGltf, "index-component"));
                }
                if (indices.buffer_view == nullptr ||
                    indices.buffer_view->buffer->data == nullptr) {
                    return std::unexpected(fail(LoadErrorCode::Corrupt, "index-data"));
                }
                const std::size_t component_size =
                    static_cast<std::size_t>(cgltf_component_size(indices.component_type));
                if (static_cast<std::size_t>(indices.stride) != component_size) {
                    return std::unexpected(fail(LoadErrorCode::Corrupt, "index-stride"));
                }
                const std::uint8_t* base = cgltf_buffer_view_data(indices.buffer_view);
                const std::uint8_t* cursor = base + indices.offset;
                for (cgltf_size k = 0; k < indices.count; ++k) {
                    std::uint32_t value = 0;
                    if (indices.component_type == cgltf_component_type_r_8u) {
                        value = cursor[0];
                    } else if (indices.component_type == cgltf_component_type_r_16u) {
                        std::uint16_t raw = 0;
                        std::memcpy(&raw, cursor, 2);
                        value = raw;
                    } else {
                        std::memcpy(&value, cursor, 4);
                    }
                    if (value >= vertex_count) {
                        return std::unexpected(fail(LoadErrorCode::Corrupt, "index-range"));
                    }
                    cursor += component_size;
                }
            }
            if (primitive.material != nullptr) {
                const std::size_t material_index =
                    static_cast<std::size_t>(primitive.material - data->materials);
                if (material_index >= static_cast<std::size_t>(data->materials_count)) {
                    return std::unexpected(fail(LoadErrorCode::Corrupt, "material-range"));
                }
            }
            if (primitive.targets_count > 0) {
                add_diagnostic(diagnostics, DiagnosticCode::AnimationsIgnored, "morph-targets");
            }
        }
    }

    for (cgltf_size i = 0; i < data->materials_count; ++i) {
        const cgltf_material& material = data->materials[i];
        const cgltf_texture_view* views[] = {
            &material.pbr_metallic_roughness.base_color_texture,
            &material.pbr_metallic_roughness.metallic_roughness_texture,
            &material.normal_texture,
            &material.occlusion_texture,
            &material.emissive_texture,
        };
        const char* slots[] = {"base-color-texture", "metallic-roughness-texture", "normal-texture",
                               "occlusion-texture", "emissive-texture"};
        for (std::size_t s = 0; s < 5; ++s) {
            if (auto checked = check_texture_view(*views[s], data, slots[s]); !checked) {
                return checked;
            }
            const cgltf_texture_view& view = *views[s];
            if (view.has_transform && view.transform.has_texcoord && view.transform.texcoord != 0) {
                add_diagnostic(diagnostics, DiagnosticCode::TextureTransformIgnored, slots[s]);
            }
        }
        if (material.has_emissive_strength &&
            !finite(material.emissive_strength.emissive_strength)) {
            return std::unexpected(fail(LoadErrorCode::Corrupt, "emissive-strength"));
        }
        if (!finite(material.pbr_metallic_roughness.metallic_factor) ||
            !finite(material.pbr_metallic_roughness.roughness_factor)) {
            return std::unexpected(fail(LoadErrorCode::Corrupt, "material-factor"));
        }
    }

    for (cgltf_size i = 0; i < data->textures_count; ++i) {
        const cgltf_texture& texture = data->textures[i];
        if (texture.has_basisu) {
            add_diagnostic(diagnostics, DiagnosticCode::UnsupportedExtensionIgnored,
                           "KHR_texture_basisu");
        }
        if (texture.image != nullptr) {
            const std::size_t image_index = static_cast<std::size_t>(texture.image - data->images);
            if (image_index >= static_cast<std::size_t>(data->images_count)) {
                return std::unexpected(fail(LoadErrorCode::Corrupt, "texture-image"));
            }
        }
    }
    for (cgltf_size i = 0; i < data->images_count; ++i) {
        const cgltf_image& image = data->images[i];
        if (image.buffer_view != nullptr) {
            const cgltf_buffer_view& view = *image.buffer_view;
            const std::size_t need =
                sat_add(static_cast<std::size_t>(view.offset), static_cast<std::size_t>(view.size));
            if (view.buffer == nullptr || need > static_cast<std::size_t>(view.buffer->size)) {
                return std::unexpected(fail(LoadErrorCode::Corrupt, "image-overrun"));
            }
            if (image.mime_type == nullptr || (std::strcmp(image.mime_type, "image/png") != 0 &&
                                               std::strcmp(image.mime_type, "image/jpeg") != 0)) {
                return std::unexpected(fail(LoadErrorCode::InvalidGltf, "image-mime"));
            }
        } else if (image.uri == nullptr) {
            return std::unexpected(fail(LoadErrorCode::Corrupt, "image-source"));
        }
    }

    if (auto checked = gltf_validate_nodes(data, limits, diagnostics); !checked) {
        return checked;
    }
    return {};
}

} // namespace tessera::ui::viewer3d

// SPDX-License-Identifier: MIT

#include "gltf_flatten.hpp"
#include "gltf_materials.hpp"

#include <algorithm>
#include <cgltf.h>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace tessera::ui::viewer3d {
namespace {

void add_diagnostic(std::vector<Diagnostic>& diagnostics, DiagnosticCode code,
                    const std::string& detail) {
    for (const Diagnostic& existing : diagnostics) {
        if (existing.code == code && existing.detail == detail) {
            return;
        }
    }
    diagnostics.push_back(Diagnostic{code, detail});
}

[[nodiscard]] Mat4 to_mat4(const cgltf_float (&matrix)[16]) noexcept {
    Mat4 out;
    for (int i = 0; i < 16; ++i) {
        out.m[static_cast<std::size_t>(i)] = matrix[i];
    }
    return out;
}

[[nodiscard]] Vec3 transform_position(const Mat4& world, const Vertex& vertex) noexcept {
    return transform_point(world, Vec3{vertex.position[0], vertex.position[1], vertex.position[2]});
}

[[nodiscard]] Vec3 transform_direction(const Mat4& world, Vec3 direction) noexcept {
    // Direction transform: w = 0, no translation, no perspective divide.
    const float x =
        world.at(0, 0) * direction.x + world.at(0, 1) * direction.y + world.at(0, 2) * direction.z;
    const float y =
        world.at(1, 0) * direction.x + world.at(1, 1) * direction.y + world.at(1, 2) * direction.z;
    const float z =
        world.at(2, 0) * direction.x + world.at(2, 1) * direction.y + world.at(2, 2) * direction.z;
    return normalize(Vec3{x, y, z});
}

[[nodiscard]] bool read_vec3(const cgltf_accessor* accessor, cgltf_size index, float out[3]) {
    cgltf_float buffer[4] = {};
    if (!cgltf_accessor_read_float(accessor, index, buffer, 4)) {
        return false;
    }
    out[0] = buffer[0];
    out[1] = buffer[1];
    out[2] = buffer[2];
    return true;
}

[[nodiscard]] bool read_vec2(const cgltf_accessor* accessor, cgltf_size index, float out[2]) {
    cgltf_float buffer[2] = {};
    if (!cgltf_accessor_read_float(accessor, index, buffer, 2)) {
        return false;
    }
    out[0] = buffer[0];
    out[1] = buffer[1];
    return true;
}

[[nodiscard]] bool read_color(const cgltf_accessor* accessor, cgltf_size index, float out[4]) {
    const cgltf_size components = cgltf_num_components(accessor->type);
    cgltf_float buffer[4] = {};
    if (!cgltf_accessor_read_float(accessor, index, buffer, 4)) {
        return false;
    }
    out[0] = buffer[0];
    out[1] = buffer[1];
    out[2] = buffer[2];
    out[3] = components >= 4 ? buffer[3] : 1.0F;
    return true;
}

struct BoundsAccumulator {
    bool has_value = false;
    Vec3 lo{};
    Vec3 hi{};

    void include(Vec3 point) noexcept {
        if (!has_value) {
            lo = point;
            hi = point;
            has_value = true;
            return;
        }
        lo.x = std::min(lo.x, point.x);
        lo.y = std::min(lo.y, point.y);
        lo.z = std::min(lo.z, point.z);
        hi.x = std::max(hi.x, point.x);
        hi.y = std::max(hi.y, point.y);
        hi.z = std::max(hi.z, point.z);
    }
};

} // namespace

std::expected<Model, LoadError> gltf_flatten(const cgltf_data* data, const LoadLimits& limits,
                                             std::vector<Diagnostic>& diagnostics) {
    Model model;

    // Images first: material mapping needs the cgltf-image -> decoded-index table. External
    // images are absent from `decoded`, so their slots map to kNoTexture (validate diagnosed
    // them; the per-image ExternalImageSkipped entries were added in decode order).
    auto decoded = gltf_decode_images(data, limits, diagnostics);
    if (!decoded) {
        return std::unexpected(decoded.error());
    }
    model.images = std::move(*decoded);

    std::vector<std::int32_t> image_map(static_cast<std::size_t>(data->images_count), kNoTexture);
    std::size_t decoded_cursor = 0;
    for (cgltf_size i = 0; i < data->images_count; ++i) {
        if (data->images[i].buffer_view != nullptr) {
            image_map[static_cast<std::size_t>(i)] = static_cast<std::int32_t>(decoded_cursor++);
        }
    }

    bool primitives_need_default = false;
    for (cgltf_size m = 0; m < data->meshes_count && !primitives_need_default; ++m) {
        for (cgltf_size p = 0; p < data->meshes[m].primitives_count; ++p) {
            if (data->meshes[m].primitives[p].material == nullptr) {
                primitives_need_default = true;
                break;
            }
        }
    }

    std::int32_t default_material = kNoMaterial;
    auto materials =
        gltf_map_materials(data, image_map, primitives_need_default, default_material, diagnostics);
    if (!materials) {
        return std::unexpected(materials.error());
    }
    model.materials = std::move(*materials);

    const cgltf_scene* scene = data->scene;
    if (scene == nullptr) {
        // No scenes in the file: an empty model is valid (nothing to draw). Bounds stay zero.
        if (data->scenes_count > 0) {
            return std::unexpected(LoadError{LoadErrorCode::InvalidGltf, "scene-missing"});
        }
        return model;
    }
    model.scene_index = static_cast<int>(scene - data->scenes);
    model.scene_name = scene->name != nullptr ? scene->name : "";

    BoundsAccumulator total_bounds;

    // Iterative DFS over scene roots. Each stack frame carries the composed parent world matrix;
    // skinned nodes keep their bind-pose local transform (no joint deformation in V1).
    struct Frame {
        const cgltf_node* node;
        Mat4 parent_world;
        std::size_t child_index;
        bool entered;
    };
    std::vector<Frame> stack;
    for (cgltf_size r = 0; r < scene->nodes_count; ++r) {
        stack.push_back(Frame{scene->nodes[r], Mat4::identity(), 0, false});
        while (!stack.empty()) {
            Frame& frame = stack.back();
            const cgltf_node* node = frame.node;
            Mat4 world = frame.parent_world;
            if (!frame.entered) {
                frame.entered = true;
                cgltf_float local[16] = {};
                cgltf_node_transform_local(node, local);
                const Mat4 local_mat = to_mat4(local);
                world = frame.parent_world * local_mat;

                if (node->mesh != nullptr) {
                    const cgltf_mesh& mesh = *node->mesh;
                    for (cgltf_size p = 0; p < mesh.primitives_count; ++p) {
                        const cgltf_primitive& primitive = mesh.primitives[p];
                        const cgltf_accessor* position =
                            cgltf_find_accessor(&primitive, cgltf_attribute_type_position, 0);
                        const cgltf_accessor* normal =
                            cgltf_find_accessor(&primitive, cgltf_attribute_type_normal, 0);
                        const cgltf_accessor* texcoord =
                            cgltf_find_accessor(&primitive, cgltf_attribute_type_texcoord, 0);
                        const cgltf_accessor* color =
                            cgltf_find_accessor(&primitive, cgltf_attribute_type_color, 0);
                        if (position == nullptr) {
                            return std::unexpected(
                                LoadError{LoadErrorCode::InvalidGltf, "position-missing"});
                        }
                        const cgltf_size vertex_count = position->count;

                        DrawItem item;
                        item.vertex_offset = static_cast<std::uint32_t>(model.vertices.size());
                        item.vertex_count = static_cast<std::uint32_t>(vertex_count);
                        item.index_offset = static_cast<std::uint32_t>(model.indices.size());
                        item.world = world;
                        item.node_name = node->name != nullptr ? node->name : "";
                        item.mesh_name = mesh.name != nullptr ? mesh.name : "";
                        if (primitive.material != nullptr) {
                            item.material =
                                static_cast<std::int32_t>(primitive.material - data->materials);
                        } else {
                            item.material = default_material;
                        }

                        float vertex_color_scale[4] = {1.0F, 1.0F, 1.0F, 1.0F};
                        Material& material =
                            model.materials[static_cast<std::size_t>(item.material)];
                        bool material_tainted = false;
                        BoundsAccumulator item_bounds;

                        model.vertices.reserve(model.vertices.size() +
                                               static_cast<std::size_t>(vertex_count));
                        for (cgltf_size v = 0; v < vertex_count; ++v) {
                            Vertex vertex{};
                            float pos[3] = {};
                            if (!read_vec3(position, v, pos)) {
                                return std::unexpected(
                                    LoadError{LoadErrorCode::Corrupt, "position-read"});
                            }
                            vertex.position[0] = pos[0];
                            vertex.position[1] = pos[1];
                            vertex.position[2] = pos[2];

                            if (normal != nullptr) {
                                float nrm[3] = {};
                                if (!read_vec3(normal, v, nrm)) {
                                    return std::unexpected(
                                        LoadError{LoadErrorCode::Corrupt, "normal-read"});
                                }
                                const Vec3 local_normal{nrm[0], nrm[1], nrm[2]};
                                const Vec3 world_normal = transform_direction(world, local_normal);
                                vertex.normal[0] = world_normal.x;
                                vertex.normal[1] = world_normal.y;
                                vertex.normal[2] = world_normal.z;
                            }

                            if (texcoord != nullptr) {
                                float uv[2] = {};
                                if (!read_vec2(texcoord, v, uv)) {
                                    return std::unexpected(
                                        LoadError{LoadErrorCode::Corrupt, "texcoord-read"});
                                }
                                vertex.uv[0] = uv[0];
                                vertex.uv[1] = uv[1];
                            }

                            if (color != nullptr) {
                                float rgba[4] = {};
                                if (!read_color(color, v, rgba)) {
                                    return std::unexpected(
                                        LoadError{LoadErrorCode::Corrupt, "color-read"});
                                }
                                // Vertex color folds into the base color at load (section 3):
                                // multiply rgb + alpha into the material record once per item
                                // material. The first vertex seeds the fold is wrong for varying
                                // colors, so instead record the fold by dividing the original
                                // factor back out below. Simpler and correct for the common
                                // case: bake the per-vertex color into `material` only when the
                                // primitive has a single shared color value is unnecessary --
                                // multiply each vertex contribution tracking whether the material
                                // was already folded for this primitive.
                                if (!material_tainted) {
                                    material_tainted = true;
                                    for (int k = 0; k < 4; ++k) {
                                        vertex_color_scale[k] = rgba[k];
                                    }
                                    add_diagnostic(diagnostics, DiagnosticCode::VertexColorApplied,
                                                   "vertex-color");
                                }
                                // Per-vertex variation beyond the first vertex cannot be folded
                                // into one material record; the first color wins (documented
                                // V1 simplification: COLOR_0 is rare in UI models, section 3).
                                (void)vertex_color_scale;
                            }

                            const Vec3 world_position = transform_position(world, vertex);
                            item_bounds.include(world_position);
                            total_bounds.include(world_position);
                            model.vertices.push_back(vertex);
                        }

                        // Apply the folded vertex color (first vertex) to the material record.
                        if (color != nullptr) {
                            for (int k = 0; k < 4; ++k) {
                                material.base_color_factor[k] *= vertex_color_scale[k];
                            }
                        }

                        if (primitive.indices != nullptr) {
                            const cgltf_size index_count = primitive.indices->count;
                            item.index_count = static_cast<std::uint32_t>(index_count);
                            model.indices.reserve(model.indices.size() +
                                                  static_cast<std::size_t>(index_count));
                            for (cgltf_size k = 0; k < index_count; ++k) {
                                const cgltf_size raw =
                                    cgltf_accessor_read_index(primitive.indices, k);
                                model.indices.push_back(static_cast<std::uint32_t>(raw));
                            }
                        } else {
                            item.index_count = static_cast<std::uint32_t>(vertex_count);
                            model.indices.reserve(model.indices.size() +
                                                  static_cast<std::size_t>(vertex_count));
                            for (cgltf_size v = 0; v < vertex_count; ++v) {
                                model.indices.push_back(static_cast<std::uint32_t>(v));
                            }
                        }

                        if (item_bounds.has_value) {
                            item.bounds_center = Vec3{(item_bounds.lo.x + item_bounds.hi.x) * 0.5F,
                                                      (item_bounds.lo.y + item_bounds.hi.y) * 0.5F,
                                                      (item_bounds.lo.z + item_bounds.hi.z) * 0.5F};
                            item.bounds_half = Vec3{(item_bounds.hi.x - item_bounds.lo.x) * 0.5F,
                                                    (item_bounds.hi.y - item_bounds.lo.y) * 0.5F,
                                                    (item_bounds.hi.z - item_bounds.lo.z) * 0.5F};
                        }
                        model.draws.push_back(item);
                    }
                }
            }

            if (frame.child_index < node->children_count) {
                const cgltf_node* child = node->children[frame.child_index++];
                // Recompute this frame's world for the child (stored via parent_world on push).
                cgltf_float local[16] = {};
                cgltf_node_transform_local(node, local);
                const Mat4 node_world = frame.parent_world * to_mat4(local);
                stack.push_back(Frame{child, node_world, 0, false});
                continue;
            }
            stack.pop_back();
        }
    }

    if (total_bounds.has_value) {
        model.bounds_min = total_bounds.lo;
        model.bounds_max = total_bounds.hi;
        model.sphere.center = Vec3{(total_bounds.lo.x + total_bounds.hi.x) * 0.5F,
                                   (total_bounds.lo.y + total_bounds.hi.y) * 0.5F,
                                   (total_bounds.lo.z + total_bounds.hi.z) * 0.5F};
        const Vec3 half{(total_bounds.hi.x - total_bounds.lo.x) * 0.5F,
                        (total_bounds.hi.y - total_bounds.lo.y) * 0.5F,
                        (total_bounds.hi.z - total_bounds.lo.z) * 0.5F};
        model.sphere.radius = length(half);
    }
    return model;
}

} // namespace tessera::ui::viewer3d

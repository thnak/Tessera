// SPDX-License-Identifier: MIT
//
// Procedural renderer scenes (ADR-099 slice 4): a UV sphere and small textured/blend quads,
// built in code with a fixed camera - no model downloads, no wall clock. The sphere exercises
// the PBR program (normals + view-depth variation); the quads exercise texture indexing and
// sorted blend. Deterministic doubles of the slice-3 `draw3d_scenes.hpp` conventions.

#pragma once

#include "tessera/ui/viewer3d/camera.hpp"
#include "tessera/ui/viewer3d/model.hpp"

#include <cmath>
#include <cstdint>
#include <vector>

namespace tessera::tests::gpu::viewer3d {

using tessera::ui::viewer3d::Mat4;
using tessera::ui::viewer3d::Model;
using tessera::ui::viewer3d::Vec3;

inline constexpr std::uint32_t kSceneSize = 128;

// The fixed camera every renderer golden uses: orbit-framed unit sphere at the origin,
// 45-degree vertical field of view, Y flipped for the framebuffer (the slice-3 convention).
[[nodiscard]] inline Mat4 scene_view_projection() {
    tessera::ui::viewer3d::OrbitCamera camera;
    camera.target = {0.0F, 0.0F, 0.0F};
    camera.yaw = 0.6F;
    camera.pitch = 0.25F;
    camera.frame_sphere({0.0F, 0.0F, 0.0F}, 1.0F);
    const Mat4 projection = tessera::ui::viewer3d::y_down(camera.projection(1.0F));
    return projection * camera.view();
}

// A UV sphere (latitudes x longitudes quads as triangle pairs), radius `radius`, with
// analytic normals (position normalized); UV spans the full texture.
[[nodiscard]] inline Model make_sphere(float radius, std::uint32_t latitudes = 24,
                                       std::uint32_t longitudes = 32) {
    Model model;
    for (std::uint32_t lat = 0; lat <= latitudes; ++lat) {
        const float theta = 3.14159265F * static_cast<float>(lat) / latitudes;
        for (std::uint32_t lon = 0; lon <= longitudes; ++lon) {
            const float phi = 2.0F * 3.14159265F * static_cast<float>(lon) / longitudes;
            const float x = radius * std::sin(theta) * std::cos(phi);
            const float y = radius * std::cos(theta);
            const float z = radius * std::sin(theta) * std::sin(phi);
            const float inv = 1.0F / (radius > 0.0F ? radius : 1.0F);
            model.vertices.push_back(
                {{x, y, z},
                 {x * inv, y * inv, z * inv},
                 {static_cast<float>(lon) / longitudes, static_cast<float>(lat) / latitudes}});
        }
    }
    for (std::uint32_t lat = 0; lat < latitudes; ++lat) {
        for (std::uint32_t lon = 0; lon < longitudes; ++lon) {
            const std::uint32_t a = lat * (longitudes + 1) + lon;
            const std::uint32_t b = a + longitudes + 1;
            model.indices.insert(model.indices.end(), {a, b, a + 1, b, b + 1, a + 1});
        }
    }
    tessera::ui::viewer3d::DrawItem draw;
    draw.vertex_offset = 0;
    draw.vertex_count = static_cast<std::uint32_t>(model.vertices.size());
    draw.index_offset = 0;
    draw.index_count = static_cast<std::uint32_t>(model.indices.size());
    draw.material = 0;
    draw.bounds_center = {0.0F, 0.0F, 0.0F};
    draw.bounds_half = {radius, radius, radius};
    model.draws = {draw};
    tessera::ui::viewer3d::Material material;
    material.base_color_factor[0] = 0.8F;
    material.base_color_factor[1] = 0.4F;
    material.base_color_factor[2] = 0.2F;
    material.metallic_factor = 0.2F;
    material.roughness_factor = 0.5F;
    model.materials = {material};
    model.bounds_min = {-radius, -radius, -radius};
    model.bounds_max = {radius, radius, radius};
    model.sphere.center = {0.0F, 0.0F, 0.0F};
    model.sphere.radius = radius;
    return model;
}

// A roughness ramp over the same sphere: `steps` materials across the draw table, one quad
// band each (new draws over the same vertex/index arrays).
inline void apply_roughness_ramp(Model& model, std::uint32_t steps = 4) {
    if (model.draws.empty() || model.indices.size() < steps * 6) {
        return;
    }
    const std::size_t band = model.indices.size() / steps;
    std::vector<tessera::ui::viewer3d::DrawItem> draws;
    model.materials.clear();
    for (std::uint32_t step = 0; step < steps; ++step) {
        tessera::ui::viewer3d::Material material;
        const float t = static_cast<float>(step) / static_cast<float>(steps - 1);
        material.base_color_factor[0] = 0.2F + 0.6F * t;
        material.base_color_factor[1] = 0.5F;
        material.base_color_factor[2] = 0.8F - 0.6F * t;
        material.metallic_factor = 0.1F;
        material.roughness_factor = 0.15F + 0.7F * t;
        model.materials.push_back(material);
        tessera::ui::viewer3d::DrawItem draw = model.draws[0];
        draw.index_offset = static_cast<std::uint32_t>(step * band);
        draw.index_count = static_cast<std::uint32_t>(
            step + 1 == steps ? model.indices.size() - step * band : band);
        draw.material = static_cast<std::int32_t>(step);
        draws.push_back(draw);
    }
    model.draws = draws;
}

} // namespace tessera::tests::gpu::viewer3d

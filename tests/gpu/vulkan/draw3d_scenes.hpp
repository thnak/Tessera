// SPDX-License-Identifier: MIT
//
// Procedural draw-3D scenes for the Vulkan slice-3 goldens (ADR-099 section 6): a per-face-coloured
// cube, two intersecting quads and a rotated cube, all built in code with a fixed camera - no model
// downloads, no wall clock. Shared by the golden comparator (draw3d_golden_tests.cpp) and the
// capability/validation runner (draw3d_vulkan_tests.cpp) so both exercise the identical scene.
//
// Conventions are the viewer's (camera.hpp): right-handed, +Y up, column-major Mat4, Vulkan depth
// [0, 1], NDC Y up, and y_down() applied once so the framebuffer is Y-down. The probe vertex stage
// reads a column-major mat4 from push constants, matching Mat4's storage exactly.

#pragma once

#include "tessera/rendering/rhi/types.hpp"
#include "tessera/ui/viewer3d/camera.hpp"

#include <array>
#include <cstdint>
#include <vector>

namespace tessera::tests::gpu::draw3d {

using tessera::ui::viewer3d::Mat4;
using tessera::ui::viewer3d::Vec3;

inline constexpr std::uint32_t kSceneSize = 128;

// One mesh vertex: position (Float3) + per-vertex colour (Float4), the probe's layout.
struct ProbeVertex {
    float position[3];
    float color[4];
};

struct Scene {
    std::vector<ProbeVertex> vertices;
    std::vector<std::uint32_t> indices;
};

// The fixed camera every scene is drawn with: eye on +Z looking at the origin, 45-degree vertical
// field of view, near 0.1 far 100, Y flipped for the framebuffer (y_down takes the projection).
[[nodiscard]] inline Mat4 scene_view_projection() {
    const Mat4 view = tessera::ui::viewer3d::look_at(Vec3{0.0F, 0.0F, 5.0F}, Vec3{0.0F, 0.0F, 0.0F},
                                                     Vec3{0.0F, 1.0F, 0.0F});
    const Mat4 projection = tessera::ui::viewer3d::y_down(
        tessera::ui::viewer3d::perspective(0.7853981634F, 1.0F, 0.1F, 100.0F));
    return projection * view;
}

[[nodiscard]] inline Scene make_cube() {
    // Faces are wound counter-clockwise seen from outside (the renderer's FrontFace default), so
    // with back-face culling only the three camera-facing faces draw. Each face is a flat colour,
    // per-vertex constant, so a golden pixel names its face exactly.
    const std::array<std::array<float, 4>, 6> colors = {{
        {1.0F, 0.0F, 0.0F, 1.0F}, // +Z front: red
        {0.0F, 1.0F, 0.0F, 1.0F}, // -Z back: green
        {0.0F, 0.0F, 1.0F, 1.0F}, // +X right: blue
        {1.0F, 1.0F, 0.0F, 1.0F}, // -X left: yellow
        {0.0F, 1.0F, 1.0F, 1.0F}, // +Y top: cyan
        {1.0F, 0.0F, 1.0F, 1.0F}, // -Y bottom: magenta
    }};
    const std::array<std::array<std::array<float, 3>, 4>, 6> faces = {{
        {{{-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}}},
        {{{1, -1, -1}, {-1, -1, -1}, {-1, 1, -1}, {1, 1, -1}}},
        {{{1, -1, 1}, {1, -1, -1}, {1, 1, -1}, {1, 1, 1}}},
        {{{-1, -1, -1}, {-1, -1, 1}, {-1, 1, 1}, {-1, 1, -1}}},
        {{{-1, 1, 1}, {1, 1, 1}, {1, 1, -1}, {-1, 1, -1}}},
        {{{-1, -1, -1}, {1, -1, -1}, {1, -1, 1}, {-1, -1, 1}}},
    }};
    Scene scene;
    for (std::size_t face = 0; face < faces.size(); ++face) {
        const std::uint32_t base = static_cast<std::uint32_t>(scene.vertices.size());
        for (const auto& corner : faces[face]) {
            scene.vertices.push_back(
                ProbeVertex{{corner[0], corner[1], corner[2]},
                            {colors[face][0], colors[face][1], colors[face][2], colors[face][3]}});
        }
        scene.indices.insert(scene.indices.end(),
                             {base, base + 1, base + 2, base, base + 2, base + 3});
    }
    return scene;
}

// A cube rotated 30 degrees about Y and 20 about X, so its edges cut diagonally through pixels -
// the MSAA case. Vertex colours are the face colours carried through the rotation. Column-major
// (m[col*4+row]): Ry(30) * Rx(20) with Rx about X and Ry about Y, right-handed.
[[nodiscard]] inline Scene make_rotated_cube() {
    const float cy = 0.8660254F; // cos(30 deg)
    const float sy = 0.5F;       // sin(30 deg)
    const float cx = 0.9396926F; // cos(20 deg)
    const float sx = 0.3420201F; // sin(20 deg)
    // Row-major view of Ry * Rx:
    //   [ cy  sy*sx  sy*cx ]
    //   [ 0   cx     -sx    ]
    //   [ -sy cy*sx  cy*cx  ]
    Mat4 rotation = Mat4::identity();
    rotation.at(0, 0) = cy;
    rotation.at(1, 0) = sy * sx;
    rotation.at(2, 0) = sy * cx;
    rotation.at(0, 1) = 0.0F;
    rotation.at(1, 1) = cx;
    rotation.at(2, 1) = -sx;
    rotation.at(0, 2) = -sy;
    rotation.at(1, 2) = cy * sx;
    rotation.at(2, 2) = cy * cx;
    Scene scene = make_cube();
    for (ProbeVertex& vertex : scene.vertices) {
        const Vec3 moved = tessera::ui::viewer3d::transform_point(
            rotation, Vec3{vertex.position[0], vertex.position[1], vertex.position[2]});
        vertex.position[0] = moved.x;
        vertex.position[1] = moved.y;
        vertex.position[2] = moved.z;
    }
    return scene;
}

// Two camera-facing quads at different depths, drawn in either order: the near red quad (half
// extent 1 at z=+0.5) covers the centre, the far blue quad (half extent 1.5 at z=-0.5) frames it.
// They do not intersect in 3D, but their projections overlap in the centre band, which is where
// depth decides - drawn far-then-near, the near quad's fragments must pass the depth test and
// overwrite; drawn near-then-far, the far quad's fragments in the overlap must fail it. The two
// images must be identical.
[[nodiscard]] inline std::array<Scene, 2> make_intersecting_quads(bool near_first) {
    const std::array<float, 4> red = {1.0F, 0.0F, 0.0F, 1.0F};
    const std::array<float, 4> blue = {0.0F, 0.0F, 1.0F, 1.0F};
    const auto quad = [](float z, float half, const std::array<float, 4>& color) {
        Scene scene;
        const std::array<std::array<float, 3>, 4> corners = {
            {{-half, -half, z}, {half, -half, z}, {half, half, z}, {-half, half, z}}};
        for (const auto& corner : corners) {
            scene.vertices.push_back(ProbeVertex{{corner[0], corner[1], corner[2]},
                                                 {color[0], color[1], color[2], color[3]}});
        }
        scene.indices = {0, 1, 2, 0, 2, 3};
        return scene;
    };
    Scene near_quad = quad(0.5F, 1.0F, red);
    Scene far_quad = quad(-0.5F, 1.5F, blue);
    if (near_first) {
        return {near_quad, far_quad};
    }
    return {far_quad, near_quad};
}

} // namespace tessera::tests::gpu::draw3d

// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/stage/scene.hpp"

#include <array>
#include <vector>

namespace tessera::stage::detail {

struct Triangle {
    std::array<Vec3, 3> p{};
    bool double_sided = false;
};

// Appends the world-space triangles of a mesh primitive. The tessellation is fixed (a sphere is 12
// segments by 6 rings, 120 triangles) so Tier 0 output never depends on libm results.
void append_triangles(const MeshData& mesh, const Mat34& world, std::vector<Triangle>& out);

// Triangle count of the primitive, without building it.
[[nodiscard]] std::uint32_t triangle_count(GeometryKind kind) noexcept;

} // namespace tessera::stage::detail

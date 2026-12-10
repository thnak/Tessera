// SPDX-License-Identifier: MIT

#include "tier0_mesh.hpp"

namespace tessera::stage::detail {

namespace {

// Sines and cosines of multiples of 30 degrees, written out so tessellation needs no libm.
constexpr float kS = 0.8660254F; // sqrt(3) / 2
constexpr std::array<float, 12> kCos{1.0F,  kS,  0.5F,  0.0F, -0.5F, -kS,
                                     -1.0F, -kS, -0.5F, 0.0F, 0.5F,  kS};
constexpr std::array<float, 12> kSin{0.0F, 0.5F,  kS,  1.0F,  kS,  0.5F,
                                     0.0F, -0.5F, -kS, -1.0F, -kS, -0.5F};
// Latitudes -90, -60, -30, 0, 30, 60, 90 degrees: the height and the ring radius.
constexpr std::array<float, 7> kRingY{-1.0F, -kS, -0.5F, 0.0F, 0.5F, kS, 1.0F};
constexpr std::array<float, 7> kRingR{0.0F, 0.5F, kS, 1.0F, kS, 0.5F, 0.0F};

bool same(Vec3 a, Vec3 b) noexcept {
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

// Keeps the winding of a mirrored (negative determinant) transform facing outward.
bool mirrored(const Mat34& m) noexcept {
    const auto& a = m.m;
    const float det = a[0] * (a[5] * a[10] - a[6] * a[9]) - a[1] * (a[4] * a[10] - a[6] * a[8]) +
                      a[2] * (a[4] * a[9] - a[5] * a[8]);
    return det < 0.0F;
}

void emit(const Mat34& world, bool flip, Vec3 a, Vec3 b, Vec3 c, bool two_sided,
          std::vector<Triangle>& out) {
    if (same(a, b) || same(b, c) || same(a, c)) {
        return; // a pole of the sphere
    }
    Triangle t;
    t.p = {transform_point(world, a), transform_point(world, flip ? c : b),
           transform_point(world, flip ? b : c)};
    t.double_sided = two_sided;
    out.push_back(t);
}

} // namespace

std::uint32_t triangle_count(GeometryKind kind) noexcept {
    switch (kind) {
    case GeometryKind::box:
        return 12;
    case GeometryKind::sphere:
        return 120;
    case GeometryKind::plane:
        return 2;
    case GeometryKind::none:
        break;
    }
    return 0;
}

void append_triangles(const MeshData& mesh, const Mat34& world, std::vector<Triangle>& out) {
    const bool flip = mirrored(world);
    switch (mesh.geometry) {
    case GeometryKind::box: {
        const Vec3 h = mesh.size * 0.5F;
        const auto corner = [&](int sx, int sy, int sz) {
            return Vec3{static_cast<float>(sx) * h.x, static_cast<float>(sy) * h.y,
                        static_cast<float>(sz) * h.z};
        };
        // Four corners per face, counter-clockwise seen from outside: +X, -X, +Y, -Y, +Z, -Z.
        const std::array<std::array<std::array<int, 3>, 4>, 6> faces{{
            {{{1, -1, -1}, {1, 1, -1}, {1, 1, 1}, {1, -1, 1}}},
            {{{-1, -1, -1}, {-1, -1, 1}, {-1, 1, 1}, {-1, 1, -1}}},
            {{{-1, 1, -1}, {-1, 1, 1}, {1, 1, 1}, {1, 1, -1}}},
            {{{-1, -1, -1}, {1, -1, -1}, {1, -1, 1}, {-1, -1, 1}}},
            {{{-1, -1, 1}, {1, -1, 1}, {1, 1, 1}, {-1, 1, 1}}},
            {{{-1, -1, -1}, {-1, 1, -1}, {1, 1, -1}, {1, -1, -1}}},
        }};
        for (const auto& f : faces) {
            const Vec3 a = corner(f[0][0], f[0][1], f[0][2]);
            const Vec3 b = corner(f[1][0], f[1][1], f[1][2]);
            const Vec3 c = corner(f[2][0], f[2][1], f[2][2]);
            const Vec3 d = corner(f[3][0], f[3][1], f[3][2]);
            emit(world, flip, a, b, c, false, out);
            emit(world, flip, a, c, d, false, out);
        }
        break;
    }
    case GeometryKind::plane: {
        const float hx = mesh.size.x * 0.5F;
        const float hy = mesh.size.y * 0.5F;
        const Vec3 a{-hx, -hy, 0.0F};
        const Vec3 b{hx, -hy, 0.0F};
        const Vec3 c{hx, hy, 0.0F};
        const Vec3 d{-hx, hy, 0.0F};
        emit(world, flip, a, b, c, true, out);
        emit(world, flip, a, c, d, true, out);
        break;
    }
    case GeometryKind::sphere: {
        const float r = mesh.size.x;
        const auto vertex = [&](std::size_t ring, std::size_t seg) {
            const std::size_t s = seg % 12;
            return Vec3{r * kRingR[ring] * kCos[s], r * kRingY[ring], r * kRingR[ring] * kSin[s]};
        };
        for (std::size_t ring = 0; ring < 6; ++ring) {
            for (std::size_t seg = 0; seg < 12; ++seg) {
                const Vec3 a = vertex(ring, seg);
                const Vec3 b = vertex(ring, seg + 1);
                const Vec3 c = vertex(ring + 1, seg + 1);
                const Vec3 d = vertex(ring + 1, seg);
                emit(world, flip, a, d, c, false, out);
                emit(world, flip, a, c, b, false, out);
            }
        }
        break;
    }
    case GeometryKind::none:
        break;
    }
}

} // namespace tessera::stage::detail

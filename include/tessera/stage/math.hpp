// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <cmath>

// Small value types for the Stage scene core (ADR-126, docs/design/stage/scene-and-elements.md).
// Floats only, no SIMD. sqrt is exact; the only other libm calls are sin and cos (Euler to
// quaternion) and tan (perspective), so a golden scene uses quaternions and a fov whose tangent is
// not near a rounding boundary rather than depending on those results bit for bit.

namespace tessera::stage {

struct Vec3 {
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
};

[[nodiscard]] constexpr Vec3 operator+(Vec3 a, Vec3 b) noexcept {
    return {a.x + b.x, a.y + b.y, a.z + b.z};
}
[[nodiscard]] constexpr Vec3 operator-(Vec3 a, Vec3 b) noexcept {
    return {a.x - b.x, a.y - b.y, a.z - b.z};
}
[[nodiscard]] constexpr Vec3 operator*(Vec3 a, float s) noexcept {
    return {a.x * s, a.y * s, a.z * s};
}
[[nodiscard]] constexpr float dot(Vec3 a, Vec3 b) noexcept {
    return a.x * b.x + a.y * b.y + a.z * b.z;
}
[[nodiscard]] constexpr Vec3 cross(Vec3 a, Vec3 b) noexcept {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
[[nodiscard]] inline Vec3 normalized(Vec3 v) noexcept {
    const float len = std::sqrt(dot(v, v));
    return len > 0.0F ? v * (1.0F / len) : Vec3{};
}

struct Quat {
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
    float w = 1.0F;
};

// A 3x4 row-major affine matrix (rotation and scale in the left 3x3, translation in the last
// column): the world transform record of the scene (48 bytes).
struct Mat34 {
    std::array<float, 12> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0};
};

// A 4x4 row-major matrix for camera math.
struct Mat4 {
    std::array<float, 16> m{1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1};
};

struct Aabb {
    Vec3 min{};
    Vec3 max{};
};

struct Ray {
    Vec3 origin{};
    Vec3 direction{0.0F, 0.0F, -1.0F}; // not required to be normalized; hit distances scale with it
};

// XYZ Euler angles in radians, applied as Rx * Ry * Rz (the three.js default order).
[[nodiscard]] Quat quat_from_euler_xyz(Vec3 euler) noexcept;
[[nodiscard]] Quat normalized(Quat q) noexcept;

[[nodiscard]] Mat34 compose(Vec3 position, Quat rotation, Vec3 scale) noexcept;
[[nodiscard]] Mat34 multiply(const Mat34& a, const Mat34& b) noexcept;
// Returns false (and the identity) for a singular matrix.
[[nodiscard]] bool invert(const Mat34& m, Mat34& out) noexcept;
[[nodiscard]] Vec3 transform_point(const Mat34& m, Vec3 p) noexcept;
[[nodiscard]] Vec3 transform_vector(const Mat34& m, Vec3 v) noexcept;
[[nodiscard]] Aabb transform_aabb(const Mat34& m, const Aabb& box) noexcept;

[[nodiscard]] Mat4 multiply(const Mat4& a, const Mat4& b) noexcept;
[[nodiscard]] Mat4 look_at(Vec3 eye, Vec3 target, Vec3 up) noexcept;
// OpenGL-style clip space (z in [-1, 1]); fov is the vertical field of view in radians.
[[nodiscard]] Mat4 perspective(float fov_y, float aspect, float near_plane,
                               float far_plane) noexcept;

} // namespace tessera::stage

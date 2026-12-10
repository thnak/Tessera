// SPDX-License-Identifier: MIT

#include "tessera/stage/math.hpp"

#include <algorithm>
#include <cmath>

namespace tessera::stage {

Quat normalized(Quat q) noexcept {
    const float len = std::sqrt(q.x * q.x + q.y * q.y + q.z * q.z + q.w * q.w);
    if (len <= 0.0F) {
        return {};
    }
    const float inv = 1.0F / len;
    return {q.x * inv, q.y * inv, q.z * inv, q.w * inv};
}

namespace {

Quat mul(Quat a, Quat b) noexcept {
    return {a.w * b.x + a.x * b.w + a.y * b.z - a.z * b.y,
            a.w * b.y - a.x * b.z + a.y * b.w + a.z * b.x,
            a.w * b.z + a.x * b.y - a.y * b.x + a.z * b.w,
            a.w * b.w - a.x * b.x - a.y * b.y - a.z * b.z};
}

} // namespace

Quat quat_from_euler_xyz(Vec3 euler) noexcept {
    const Quat qx{std::sin(euler.x * 0.5F), 0.0F, 0.0F, std::cos(euler.x * 0.5F)};
    const Quat qy{0.0F, std::sin(euler.y * 0.5F), 0.0F, std::cos(euler.y * 0.5F)};
    const Quat qz{0.0F, 0.0F, std::sin(euler.z * 0.5F), std::cos(euler.z * 0.5F)};
    return normalized(mul(mul(qx, qy), qz));
}

Mat34 compose(Vec3 p, Quat q, Vec3 s) noexcept {
    q = normalized(q);
    const float xx = q.x * q.x;
    const float yy = q.y * q.y;
    const float zz = q.z * q.z;
    const float xy = q.x * q.y;
    const float xz = q.x * q.z;
    const float yz = q.y * q.z;
    const float wx = q.w * q.x;
    const float wy = q.w * q.y;
    const float wz = q.w * q.z;
    Mat34 r;
    r.m = {(1.0F - 2.0F * (yy + zz)) * s.x, 2.0F * (xy - wz) * s.y,
           2.0F * (xz + wy) * s.z,          p.x,
           2.0F * (xy + wz) * s.x,          (1.0F - 2.0F * (xx + zz)) * s.y,
           2.0F * (yz - wx) * s.z,          p.y,
           2.0F * (xz - wy) * s.x,          2.0F * (yz + wx) * s.y,
           (1.0F - 2.0F * (xx + yy)) * s.z, p.z};
    return r;
}

Mat34 multiply(const Mat34& a, const Mat34& b) noexcept {
    Mat34 r;
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 4; ++col) {
            float v = a.m[row * 4 + 0] * b.m[0 * 4 + col] + a.m[row * 4 + 1] * b.m[1 * 4 + col] +
                      a.m[row * 4 + 2] * b.m[2 * 4 + col];
            if (col == 3) {
                v += a.m[row * 4 + 3];
            }
            r.m[row * 4 + col] = v;
        }
    }
    return r;
}

bool invert(const Mat34& s, Mat34& out) noexcept {
    const auto& m = s.m;
    const float c00 = m[5] * m[10] - m[6] * m[9];
    const float c01 = m[6] * m[8] - m[4] * m[10];
    const float c02 = m[4] * m[9] - m[5] * m[8];
    const float det = m[0] * c00 + m[1] * c01 + m[2] * c02;
    if (std::abs(det) < 1.0e-20F) {
        out = Mat34{};
        return false;
    }
    const float inv = 1.0F / det;
    const float i00 = c00 * inv;
    const float i01 = (m[2] * m[9] - m[1] * m[10]) * inv;
    const float i02 = (m[1] * m[6] - m[2] * m[5]) * inv;
    const float i10 = c01 * inv;
    const float i11 = (m[0] * m[10] - m[2] * m[8]) * inv;
    const float i12 = (m[2] * m[4] - m[0] * m[6]) * inv;
    const float i20 = c02 * inv;
    const float i21 = (m[1] * m[8] - m[0] * m[9]) * inv;
    const float i22 = (m[0] * m[5] - m[1] * m[4]) * inv;
    out.m = {i00, i01, i02, -(i00 * m[3] + i01 * m[7] + i02 * m[11]),
             i10, i11, i12, -(i10 * m[3] + i11 * m[7] + i12 * m[11]),
             i20, i21, i22, -(i20 * m[3] + i21 * m[7] + i22 * m[11])};
    return true;
}

Vec3 transform_vector(const Mat34& m, Vec3 v) noexcept {
    return {m.m[0] * v.x + m.m[1] * v.y + m.m[2] * v.z, m.m[4] * v.x + m.m[5] * v.y + m.m[6] * v.z,
            m.m[8] * v.x + m.m[9] * v.y + m.m[10] * v.z};
}

Vec3 transform_point(const Mat34& m, Vec3 p) noexcept {
    const Vec3 v = transform_vector(m, p);
    return {v.x + m.m[3], v.y + m.m[7], v.z + m.m[11]};
}

Aabb transform_aabb(const Mat34& m, const Aabb& box) noexcept {
    // Arvo's method: the extent of a transformed box is the sum of the absolute matrix entries.
    const Vec3 center = (box.min + box.max) * 0.5F;
    const Vec3 half = (box.max - box.min) * 0.5F;
    const Vec3 c = transform_point(m, center);
    const Vec3 h{std::abs(m.m[0]) * half.x + std::abs(m.m[1]) * half.y + std::abs(m.m[2]) * half.z,
                 std::abs(m.m[4]) * half.x + std::abs(m.m[5]) * half.y + std::abs(m.m[6]) * half.z,
                 std::abs(m.m[8]) * half.x + std::abs(m.m[9]) * half.y +
                     std::abs(m.m[10]) * half.z};
    return {c - h, c + h};
}

Mat4 multiply(const Mat4& a, const Mat4& b) noexcept {
    Mat4 r;
    for (int row = 0; row < 4; ++row) {
        for (int col = 0; col < 4; ++col) {
            float v = 0.0F;
            for (int k = 0; k < 4; ++k) {
                v += a.m[row * 4 + k] * b.m[k * 4 + col];
            }
            r.m[row * 4 + col] = v;
        }
    }
    return r;
}

Mat4 look_at(Vec3 eye, Vec3 target, Vec3 up) noexcept {
    const Vec3 f = normalized(target - eye);
    Vec3 s = normalized(cross(f, up));
    if (dot(s, s) == 0.0F) {
        s = Vec3{1.0F, 0.0F, 0.0F}; // looking along the up axis: any perpendicular will do
    }
    const Vec3 u = cross(s, f);
    Mat4 r;
    r.m = {s.x,  s.y,  s.z,  -dot(s, eye), u.x, u.y, u.z, -dot(u, eye),
           -f.x, -f.y, -f.z, dot(f, eye),  0,   0,   0,   1};
    return r;
}

Mat4 perspective(float fov_y, float aspect, float near_plane, float far_plane) noexcept {
    const float t = 1.0F / std::tan(fov_y * 0.5F);
    Mat4 r;
    r.m = {t / aspect,
           0,
           0,
           0,
           0,
           t,
           0,
           0,
           0,
           0,
           (far_plane + near_plane) / (near_plane - far_plane),
           2.0F * far_plane * near_plane / (near_plane - far_plane),
           0,
           0,
           -1,
           0};
    return r;
}

} // namespace tessera::stage

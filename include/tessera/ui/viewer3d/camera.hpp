// SPDX-License-Identifier: MIT
//
// Orbit camera for the 3D viewer (ADR-099, docs/design/viewer3d.md section 11, slice 0): pure
// float math with no GPU, scene or RHI dependency, so the same code runs on the null backend, in
// Wasm and in unit tests.
//
// Conventions (fixed here so the renderer and the picking path cannot disagree):
//   * right-handed world, +Y up, the camera looks down its own -Z;
//   * matrices are column-major, `m[col * 4 + row]`, and multiply column vectors (`M * v`);
//   * clip space is Vulkan-style depth [0, 1] and NDC Y up. The renderer applies y_down() once to
//     match the 2D scene's Y-down framebuffer; picking takes pixel coordinates with Y down.

#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <optional>

namespace tessera::ui::viewer3d {

inline constexpr float kPi = 3.14159265358979323846F;

struct Vec3 {
    float x = 0;
    float y = 0;
    float z = 0;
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
[[nodiscard]] inline float length(Vec3 a) noexcept {
    return std::sqrt(dot(a, a));
}
// A zero vector stays zero instead of becoming NaN.
[[nodiscard]] inline Vec3 normalize(Vec3 a) noexcept {
    const float len = length(a);
    return len > 0.0F ? a * (1.0F / len) : Vec3{};
}

struct Mat4 {
    std::array<float, 16> m{};

    [[nodiscard]] static constexpr Mat4 identity() noexcept {
        Mat4 out;
        out.m[0] = out.m[5] = out.m[10] = out.m[15] = 1.0F;
        return out;
    }
    [[nodiscard]] constexpr float at(int row, int col) const noexcept {
        return m[static_cast<std::size_t>(col * 4 + row)];
    }
    constexpr float& at(int row, int col) noexcept {
        return m[static_cast<std::size_t>(col * 4 + row)];
    }
};

[[nodiscard]] constexpr Mat4 operator*(const Mat4& a, const Mat4& b) noexcept {
    Mat4 out;
    for (int col = 0; col < 4; ++col) {
        for (int row = 0; row < 4; ++row) {
            float sum = 0;
            for (int k = 0; k < 4; ++k) {
                sum += a.at(row, k) * b.at(k, col);
            }
            out.at(row, col) = sum;
        }
    }
    return out;
}

// Transforms a point (w = 1) and divides by w. A w of 0 returns the undivided xyz.
[[nodiscard]] constexpr Vec3 transform_point(const Mat4& a, Vec3 p) noexcept {
    const float x = a.at(0, 0) * p.x + a.at(0, 1) * p.y + a.at(0, 2) * p.z + a.at(0, 3);
    const float y = a.at(1, 0) * p.x + a.at(1, 1) * p.y + a.at(1, 2) * p.z + a.at(1, 3);
    const float z = a.at(2, 0) * p.x + a.at(2, 1) * p.y + a.at(2, 2) * p.z + a.at(2, 3);
    const float w = a.at(3, 0) * p.x + a.at(3, 1) * p.y + a.at(3, 2) * p.z + a.at(3, 3);
    return w != 0.0F ? Vec3{x / w, y / w, z / w} : Vec3{x, y, z};
}

// Right-handed look-at: the camera sits at `eye` and looks down its -Z toward `target`.
[[nodiscard]] inline Mat4 look_at(Vec3 eye, Vec3 target, Vec3 up) noexcept {
    const Vec3 f = normalize(target - eye);
    const Vec3 s = normalize(cross(f, up));
    const Vec3 u = cross(s, f);
    Mat4 out = Mat4::identity();
    out.at(0, 0) = s.x;
    out.at(0, 1) = s.y;
    out.at(0, 2) = s.z;
    out.at(1, 0) = u.x;
    out.at(1, 1) = u.y;
    out.at(1, 2) = u.z;
    out.at(2, 0) = -f.x;
    out.at(2, 1) = -f.y;
    out.at(2, 2) = -f.z;
    out.at(0, 3) = -dot(s, eye);
    out.at(1, 3) = -dot(u, eye);
    out.at(2, 3) = dot(f, eye);
    return out;
}

// Right-handed perspective, depth [0, 1] (near -> 0, far -> 1), NDC Y up.
[[nodiscard]] inline Mat4 perspective(float fov_y, float aspect, float near_z,
                                      float far_z) noexcept {
    const float f = 1.0F / std::tan(fov_y * 0.5F);
    Mat4 out;
    out.at(0, 0) = f / aspect;
    out.at(1, 1) = f;
    out.at(2, 2) = far_z / (near_z - far_z);
    out.at(2, 3) = near_z * far_z / (near_z - far_z);
    out.at(3, 2) = -1.0F;
    return out;
}

// Flips NDC Y so a Y-up projection lands in the 2D scene's Y-down framebuffer.
[[nodiscard]] constexpr Mat4 y_down(const Mat4& projection) noexcept {
    Mat4 flip = Mat4::identity();
    flip.at(1, 1) = -1.0F;
    return flip * projection;
}

struct Ray {
    Vec3 origin;
    Vec3 direction; // unit length
};

// Distance along the ray to the first hit, or nullopt. The slab test; an origin inside the box
// hits at 0.
[[nodiscard]] inline std::optional<float> intersect_aabb(const Ray& ray, Vec3 lo,
                                                         Vec3 hi) noexcept {
    float t_min = 0.0F;
    float t_max = INFINITY;
    const float o[3] = {ray.origin.x, ray.origin.y, ray.origin.z};
    const float d[3] = {ray.direction.x, ray.direction.y, ray.direction.z};
    const float a[3] = {lo.x, lo.y, lo.z};
    const float b[3] = {hi.x, hi.y, hi.z};
    for (int i = 0; i < 3; ++i) {
        if (d[i] == 0.0F) {
            if (o[i] < a[i] || o[i] > b[i]) {
                return std::nullopt;
            }
            continue;
        }
        float t0 = (a[i] - o[i]) / d[i];
        float t1 = (b[i] - o[i]) / d[i];
        if (t0 > t1) {
            std::swap(t0, t1);
        }
        t_min = std::max(t_min, t0);
        t_max = std::min(t_max, t1);
        if (t_min > t_max) {
            return std::nullopt;
        }
    }
    return t_min;
}

// Moller-Trumbore, front and back faces. Distance along the ray, or nullopt.
[[nodiscard]] inline std::optional<float> intersect_triangle(const Ray& ray, Vec3 a, Vec3 b,
                                                             Vec3 c) noexcept {
    const Vec3 e1 = b - a;
    const Vec3 e2 = c - a;
    const Vec3 p = cross(ray.direction, e2);
    const float det = dot(e1, p);
    if (std::fabs(det) < 1e-12F) {
        return std::nullopt;
    }
    const float inv = 1.0F / det;
    const Vec3 t = ray.origin - a;
    const float u = dot(t, p) * inv;
    if (u < 0.0F || u > 1.0F) {
        return std::nullopt;
    }
    const Vec3 q = cross(t, e1);
    const float v = dot(ray.direction, q) * inv;
    if (v < 0.0F || u + v > 1.0F) {
        return std::nullopt;
    }
    const float dist = dot(e2, q) * inv;
    return dist >= 0.0F ? std::optional<float>(dist) : std::nullopt;
}

struct OrbitCamera {
    Vec3 target{};
    float yaw = 0;   // radians about +Y; 0 puts the eye on +Z of the target
    float pitch = 0; // radians above the horizon, clamped to +-kMaxPitch
    float distance = 5.0F;
    float fov_y = 0.8726646F; // 50 degrees
    float near_z = 0.05F;
    float far_z = 500.0F;
    float min_distance = 0.1F;
    float max_distance = 1000.0F;

    static constexpr float kMaxPitch = 1.55F; // just under pi / 2 so look_at never degenerates

    [[nodiscard]] Vec3 eye() const noexcept {
        const float cp = std::cos(pitch);
        return target + Vec3{std::sin(yaw) * cp, std::sin(pitch), std::cos(yaw) * cp} * distance;
    }
    [[nodiscard]] Mat4 view() const noexcept {
        return look_at(eye(), target, {0, 1, 0});
    }
    [[nodiscard]] Mat4 projection(float aspect) const noexcept {
        return perspective(fov_y, aspect, near_z, far_z);
    }
    [[nodiscard]] Mat4 view_projection(float aspect) const noexcept {
        return projection(aspect) * view();
    }

    void clamp() noexcept {
        pitch = std::clamp(pitch, -kMaxPitch, kMaxPitch);
        distance = std::clamp(distance, min_distance, max_distance);
    }
    // Radians; positive yaw turns the eye toward +X, positive pitch raises it.
    void orbit(float d_yaw, float d_pitch) noexcept {
        yaw = std::remainder(yaw + d_yaw, 2.0F * kPi);
        pitch += d_pitch;
        clamp();
    }
    // factor < 1 moves closer, > 1 away; multiplicative so the feel is scale independent.
    void zoom(float factor) noexcept {
        distance *= factor;
        clamp();
    }
    // Pans the target in the camera plane by a pointer delta in pixels (Y down), so the point
    // under the pointer follows it at the target's depth.
    void pan(float dx_pixels, float dy_pixels, float viewport_height) noexcept {
        if (viewport_height <= 0.0F) {
            return;
        }
        const Vec3 forward = normalize(target - eye());
        const Vec3 right = normalize(cross(forward, {0, 1, 0}));
        const Vec3 up = cross(right, forward);
        const float per_pixel = 2.0F * distance * std::tan(fov_y * 0.5F) / viewport_height;
        target = target + right * (-dx_pixels * per_pixel) + up * (dy_pixels * per_pixel);
    }
    // Centers a bounding sphere and backs off until it fits the vertical field of view, then
    // fits the clip planes around it so depth precision follows the model size.
    void frame_sphere(Vec3 center, float radius) noexcept {
        radius = std::max(radius, 1e-4F);
        target = center;
        distance = radius / std::sin(fov_y * 0.5F) * 1.1F;
        min_distance = radius * 0.05F;
        max_distance = radius * 50.0F;
        near_z = std::max(distance - radius * 1.5F, radius * 0.01F);
        far_z = distance + radius * 1.5F;
        clamp();
    }
    // World-space ray through a pixel of a width x height viewport (Y down, pixel centers at
    // +0.5). A degenerate viewport yields the central ray.
    [[nodiscard]] Ray pick_ray(float px, float py, float width, float height) const noexcept {
        const Vec3 origin = eye();
        const Vec3 forward = normalize(target - origin);
        const Vec3 right = normalize(cross(forward, {0, 1, 0}));
        const Vec3 up = cross(right, forward);
        if (width <= 0.0F || height <= 0.0F) {
            return {origin, forward};
        }
        const float ndc_x = 2.0F * px / width - 1.0F;
        const float ndc_y = 1.0F - 2.0F * py / height;
        const float half_h = std::tan(fov_y * 0.5F);
        const float half_w = half_h * (width / height);
        return {origin, normalize(forward + right * (ndc_x * half_w) + up * (ndc_y * half_h))};
    }
};

} // namespace tessera::ui::viewer3d

// SPDX-License-Identifier: MIT

// The geometric vocabulary of the RHI: extents, rectangles, colour, scissors, viewports and the
// affine transform. Split out of `types.hpp` (build-time analysis, header reach): layout, paint and
// chart headers read these types without needing a backend, a texture format or a pipeline
// descriptor, so they include this header and not the whole RHI surface.
#pragma once

#include <cmath>
#include <cstdint>

namespace tessera::rendering::rhi {

struct Extent2D {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

struct Offset2D {
    std::int32_t x = 0;
    std::int32_t y = 0;
};

struct Rect {
    float x = 0;
    float y = 0;
    float width = 0;
    float height = 0;

    [[nodiscard]] float right() const {
        return x + width;
    }
    [[nodiscard]] float bottom() const {
        return y + height;
    }

    [[nodiscard]] bool contains(float px, float py) const {
        return px >= x && py >= y && px < right() && py < bottom();
    }
};

struct Color {
    float r = 0;
    float g = 0;
    float b = 0;
    float a = 1;
};

constexpr Color rgba8(std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a = 255) {
    constexpr float kScale = 1.0f / 255.0f;
    return Color{static_cast<float>(r) * kScale, static_cast<float>(g) * kScale,
                 static_cast<float>(b) * kScale, static_cast<float>(a) * kScale};
}

struct Scissor {
    std::int32_t x = 0;
    std::int32_t y = 0;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
};

inline Scissor intersect(const Scissor& a, const Scissor& b) {
    const std::int32_t left = a.x > b.x ? a.x : b.x;
    const std::int32_t top = a.y > b.y ? a.y : b.y;
    const std::int32_t right =
        (a.x + static_cast<std::int32_t>(a.width)) < (b.x + static_cast<std::int32_t>(b.width))
            ? (a.x + static_cast<std::int32_t>(a.width))
            : (b.x + static_cast<std::int32_t>(b.width));
    const std::int32_t bottom =
        (a.y + static_cast<std::int32_t>(a.height)) < (b.y + static_cast<std::int32_t>(b.height))
            ? (a.y + static_cast<std::int32_t>(a.height))
            : (b.y + static_cast<std::int32_t>(b.height));
    if (right <= left || bottom <= top) {
        return Scissor{};
    }
    return Scissor{left, top, static_cast<std::uint32_t>(right - left),
                   static_cast<std::uint32_t>(bottom - top)};
}

struct Viewport {
    float x = 0;
    float y = 0;
    float width = 0;
    float height = 0;
    float min_depth = 0;
    float max_depth = 1;
};

// Row-major affine transform:
//   [ m0 m1 m2 ]   [ x ]
//   [ m3 m4 m5 ] * [ y ]
//   [  0  0  1 ]   [ 1 ]
struct Mat3 {
    float m[9] = {1, 0, 0, 0, 1, 0, 0, 0, 1};

    [[nodiscard]] static Mat3 identity() {
        return Mat3{};
    }

    [[nodiscard]] static Mat3 translation(float x, float y) {
        Mat3 result;
        result.m[2] = x;
        result.m[5] = y;
        return result;
    }

    [[nodiscard]] static Mat3 scale(float x, float y) {
        Mat3 result;
        result.m[0] = x;
        result.m[4] = y;
        return result;
    }

    [[nodiscard]] static Mat3 rotation(float radians);

    [[nodiscard]] Mat3 operator*(const Mat3& other) const;

    void transform_point(float x, float y, float& out_x, float& out_y) const {
        out_x = m[0] * x + m[1] * y + m[2];
        out_y = m[3] * x + m[4] * y + m[5];
    }

    [[nodiscard]] bool try_inverse(Mat3& out) const;
};

inline Mat3 Mat3::rotation(float radians) {
    const float c = std::cos(radians);
    const float s = std::sin(radians);
    Mat3 result;
    result.m[0] = c;
    result.m[1] = -s;
    result.m[3] = s;
    result.m[4] = c;
    return result;
}

inline Mat3 Mat3::operator*(const Mat3& other) const {
    Mat3 result;
    for (int row = 0; row < 3; ++row) {
        for (int col = 0; col < 3; ++col) {
            float sum = 0;
            for (int k = 0; k < 3; ++k) {
                sum += m[row * 3 + k] * other.m[k * 3 + col];
            }
            result.m[row * 3 + col] = sum;
        }
    }
    return result;
}

inline bool Mat3::try_inverse(Mat3& out) const {
    const float determinant = m[0] * m[4] - m[1] * m[3];
    if (std::abs(determinant) < 1.0e-6f) {
        return false;
    }

    const float inverse_determinant = 1.0f / determinant;
    out = Mat3{};
    out.m[0] = m[4] * inverse_determinant;
    out.m[1] = -m[1] * inverse_determinant;
    out.m[2] = (m[1] * m[5] - m[4] * m[2]) * inverse_determinant;
    out.m[3] = -m[3] * inverse_determinant;
    out.m[4] = m[0] * inverse_determinant;
    out.m[5] = (m[3] * m[2] - m[0] * m[5]) * inverse_determinant;
    return true;
}

} // namespace tessera::rendering::rhi

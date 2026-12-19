// SPDX-License-Identifier: MIT
//
// The gradient payload of a scene node's paint data (linear, radial, conic), split out of
// paint_data.hpp so that header stays within the 500-line limit; paint_data.hpp includes it.

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>

namespace tessera::ui {

// Gradient background (V1 linear, issue #613 radial). Stops are clamped to [0,1] and sorted by
// offset; equal offsets keep their input order and the later stop wins at the duplicate sample
// point (documented rule). Interpolation is encoded-space (sRGB bytes, no linearization) - the V1
// sRGB approximation - and the paint pass folds node opacity into each stop's alpha before handing
// the gradient to a sink.
//
// One struct with a shape tag rather than two types: a node paints one background image, and a
// second stop array would grow PaintData past its recorded budget
// (tests/golden/perf/memory_budget.json `paint_slot_bytes`).
struct LinearGradientStop {
    float offset = 0.0f;
    rendering::rhi::Color color;

    bool operator==(const LinearGradientStop& other) const {
        return offset == other.offset && color.r == other.color.r && color.g == other.color.g &&
               color.b == other.color.b && color.a == other.color.a;
    }
};

enum class GradientShape : std::uint8_t {
    Linear,
    Radial,
    // `conic-gradient()` (issue #617): the sweep starts at `from_angle_degrees` and runs clockwise
    // around the payload's centre.
    Conic,
};

// The radial geometry of a gradient payload (issue #613): `center_x`/`center_y` are fractions of
// the node's border box (0.5, 0.5 is the CSS default centre) and `radius_x`/`radius_y` are
// fractions of the box's width/height, so a payload set in code scales with the node instead of
// freezing a pixel size. The paint pass resolves both against the box it paints. A circle has
// `radius_x == radius_y`.
struct RadialGradientGeometry {
    float center_x = 0.5f;
    float center_y = 0.5f;
    float radius_x = 0.5f;
    float radius_y = 0.5f;

    bool operator==(const RadialGradientGeometry&) const = default;
};

struct LinearGradient {
    static constexpr std::size_t kMaxStops = 8;
    std::array<LinearGradientStop, kMaxStops> stops{};
    std::size_t stop_count = 0;
    // A payload is one shape, so the linear angle and the radial geometry share one slot rather
    // than sitting side by side. That keeps `PaintData` inside its recorded budget
    // (tests/golden/perf/memory_budget.json `paint_slot_bytes`). `angle_degrees` uses the CSS
    // convention: 0 = to top, 90 = to right, 180 = to bottom.
    union {
        float angle_degrees;
        RadialGradientGeometry radial;
    };
    // Conic only: the sweep's start angle, measured from 12 o'clock clockwise.
    float from_angle_degrees = 0.0f;
    GradientShape shape = GradientShape::Linear;
    // `repeating-linear-gradient()` / `repeating-radial-gradient()` (issue #613): the authored ramp
    // repeats over the gradient line or radius. The paint pass expands it, so a sink still sees one
    // ordinary stop list.
    bool repeating = false;

    LinearGradient()
        : angle_degrees(180.0f) {}

    [[nodiscard]] bool is_radial() const {
        return shape == GradientShape::Radial;
    }

    bool operator==(const LinearGradient& other) const {
        if (shape != other.shape || stop_count != other.stop_count ||
            repeating != other.repeating) {
            return false;
        }
        if (shape == GradientShape::Radial) {
            if (!(radial == other.radial)) {
                return false;
            }
        } else if (angle_degrees != other.angle_degrees) {
            return false;
        }
        return std::equal(stops.begin(), stops.begin() + stop_count, other.stops.begin());
    }
};

// The radial payload is the same struct with `shape == Radial`; this alias keeps the call sites
// that name the shape readable without a second stop array.
using RadialGradient = LinearGradient;

} // namespace tessera::ui

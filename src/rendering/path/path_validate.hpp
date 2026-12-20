// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/path/path_model.hpp"

#include <cmath>
#include <cstddef>

namespace tessera::rendering::path {

// Validates a gradient paint: finite geometry and transform, a legal radius for a radial gradient,
// at least one stop, and offsets that are finite, inside [0, 1] and non-decreasing.
[[nodiscard]] inline bool validate_gradient(const GradientPaint& gradient) {
    const auto finite = [](float value) { return std::isfinite(value); };
    for (const float value : gradient.m) {
        if (!finite(value)) {
            return false;
        }
    }
    if (gradient.kind == GradientKind::linear) {
        if (!finite(gradient.x1) || !finite(gradient.y1) || !finite(gradient.x2) ||
            !finite(gradient.y2)) {
            return false;
        }
    } else {
        if (!finite(gradient.cx) || !finite(gradient.cy) || !finite(gradient.r) ||
            !finite(gradient.fx) || !finite(gradient.fy) || !finite(gradient.fr) ||
            gradient.r < 0.0f || gradient.fr < 0.0f) {
            return false;
        }
    }
    if (gradient.stops.empty()) {
        return false;
    }
    float previous = 0.0f;
    for (const GradientStop& stop : gradient.stops) {
        if (!finite(stop.offset) || stop.offset < 0.0f || stop.offset > 1.0f ||
            stop.offset < previous) {
            return false;
        }
        previous = stop.offset;
    }
    return true;
}

// Shared segment-stream validation: a sub-path starts with move_to and ends with close or with
// the end of the list; every drawing command needs an open sub-path. Backends reject inputs with
// the same rule, so the seam behaves identically with and without a third-party rasterizer.
[[nodiscard]] inline bool validate_path(const Path& path) {
    bool in_subpath = false;
    for (const PathSegment& segment : path.segments) {
        switch (segment.kind) {
        case SegmentKind::move_to:
            in_subpath = true;
            break;
        case SegmentKind::line_to:
        case SegmentKind::quad_to:
        case SegmentKind::cubic_to:
            if (!in_subpath) {
                return false;
            }
            break;
        case SegmentKind::close:
            if (!in_subpath) {
                return false;
            }
            in_subpath = false;
            break;
        }
    }
    return true;
}

// Paint validation shared by the backends: a gradient is exclusive with its solid partner and must
// itself be valid; a stroke needs a positive width and a non-negative miter limit. Fill and stroke
// are optional; an unpainted shape is legal (it draws nothing).
[[nodiscard]] inline bool validate_paint(const PaintStyle& paint) {
    if (paint.fill.has_value() && paint.fill_gradient.has_value()) {
        return false;
    }
    if (paint.fill_gradient.has_value() && !validate_gradient(*paint.fill_gradient)) {
        return false;
    }
    if (paint.stroke_gradient.has_value()) {
        if (!paint.stroke.has_value() || !validate_gradient(*paint.stroke_gradient)) {
            return false;
        }
    }
    if (!paint.stroke.has_value()) {
        return true;
    }
    if (!(paint.stroke->width > 0.0f) || !(paint.stroke->miter_limit >= 0.0f) ||
        !std::isfinite(paint.stroke->dash_offset)) {
        return false;
    }
    // A dash entry is a non-negative finite length; a pattern whose lengths are all zero is solid
    // rather than invalid, so the backends may treat it as such.
    for (const float length : paint.stroke->dash) {
        if (!std::isfinite(length) || length < 0.0f) {
            return false;
        }
    }
    return true;
}

} // namespace tessera::rendering::path

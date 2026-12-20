// SPDX-License-Identifier: MIT
//
// The geometry the frame pipeline's damage step uses to cover an interpolated box: the box a matrix
// maps a rect onto, its device-space corners, and the matrix a node paints with under a paint view.
// Split out of frame_pipeline.cpp, which is at its size limit.

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>

namespace tessera::ui::frame::detail {

namespace rhi = tessera::rendering::rhi;

// The axis-aligned box a matrix maps `rect` onto (the same rule Node::world_bounds uses).
inline rhi::Rect transformed_aabb(const rhi::Mat3& matrix, const rhi::Rect& rect) {
    const float xs[4] = {rect.x, rect.right(), rect.right(), rect.x};
    const float ys[4] = {rect.y, rect.y, rect.bottom(), rect.bottom()};
    float min_x = std::numeric_limits<float>::max();
    float min_y = std::numeric_limits<float>::max();
    float max_x = std::numeric_limits<float>::lowest();
    float max_y = std::numeric_limits<float>::lowest();
    for (int index = 0; index < 4; ++index) {
        float x = 0.0f;
        float y = 0.0f;
        matrix.transform_point(xs[index], ys[index], x, y);
        min_x = std::min(min_x, x);
        min_y = std::min(min_y, y);
        max_x = std::max(max_x, x);
        max_y = std::max(max_y, y);
    }
    return rhi::Rect{min_x, min_y, max_x - min_x, max_y - min_y};
}

// Device-pixel corners of `rect` under `matrix`, in a fixed order, for distance comparison.
inline std::array<float, 8> device_corners(const rhi::Mat3& matrix, const rhi::Rect& rect,
                                           float scale) {
    const float xs[4] = {rect.x, rect.right(), rect.right(), rect.x};
    const float ys[4] = {rect.y, rect.y, rect.bottom(), rect.bottom()};
    std::array<float, 8> corners{};
    for (std::size_t index = 0; index < 4; ++index) {
        matrix.transform_point(xs[index], ys[index], corners[index * 2], corners[index * 2 + 1]);
        corners[index * 2] *= scale;
        corners[index * 2 + 1] *= scale;
    }
    return corners;
}

inline bool moved_less_than(const std::array<float, 8>& a, const std::array<float, 8>& b,
                            float limit) {
    for (std::size_t index = 0; index < 8; ++index) {
        if (std::abs(a[index] - b[index]) >= limit) {
            return false;
        }
    }
    return true;
}

// The matrix `node` paints with under `view`, composed exactly like the paint pass composes it:
// painted_world(n) = painted_world(parent) * translation(-parent_scroll) *
//                    scale(parent_zoom) * translation(bounds.xy) * local(n). Kept here so damage
//                    can cover the interpolated box; paint_pass.cpp composes the same formula
//                    incrementally.
inline rhi::Mat3 painted_world(const Node& node, const paint::PaintView& view) {
    const std::optional<rhi::Mat3> own = view.local_transform(node.id());
    rhi::Mat3 world =
        rhi::Mat3::translation(node.bounds().x, node.bounds().y) * own.value_or(node.transform());
    bool overridden = own.has_value();
    for (const Node* parent = node.parent(); parent != nullptr; parent = parent->parent()) {
        const std::optional<rhi::Mat3> local = view.local_transform(parent->id());
        overridden = overridden || local.has_value();
        const float zoom = parent->zoom();
        world = rhi::Mat3::translation(parent->bounds().x, parent->bounds().y) *
                local.value_or(parent->transform()) *
                rhi::Mat3::translation(-parent->scroll_x(), -parent->scroll_y()) *
                (zoom == 1.0f ? world : rhi::Mat3::scale(zoom, zoom) * world);
    }
    return overridden ? world : node.world_transform();
}

} // namespace tessera::ui::frame::detail

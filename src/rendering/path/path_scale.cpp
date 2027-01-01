// SPDX-License-Identifier: MIT

#include "tessera/rendering/path/path_scale.hpp"

namespace tessera::rendering::path {

std::vector<PathShape> scale_path_shapes(std::span<const PathShape> shapes, float scale) {
    if (!(scale > 0.0f) || scale == 1.0f) {
        return {};
    }
    std::vector<PathShape> scaled(shapes.begin(), shapes.end());
    for (PathShape& shape : scaled) {
        for (PathSegment& segment : shape.path.segments) {
            segment.p0 = {segment.p0.x * scale, segment.p0.y * scale};
            segment.p1 = {segment.p1.x * scale, segment.p1.y * scale};
            segment.p2 = {segment.p2.x * scale, segment.p2.y * scale};
        }
        if (shape.paint.stroke.has_value()) {
            shape.paint.stroke->width *= scale;
            // Dash lengths and phase are in the same user units as the geometry.
            for (float& length : shape.paint.stroke->dash) {
                length *= scale;
            }
            shape.paint.stroke->dash_offset *= scale;
        }
        // The gradient transform maps gradient space to document coordinates, so scaling the
        // document scales every coefficient of its 2x3 affine (the gradient-space coordinates
        // themselves stay untouched).
        for (std::optional<GradientPaint>* gradient :
             {&shape.paint.fill_gradient, &shape.paint.stroke_gradient}) {
            if (!gradient->has_value()) {
                continue;
            }
            for (float& coefficient : (*gradient)->m) {
                coefficient *= scale;
            }
        }
    }
    return scaled;
}

} // namespace tessera::rendering::path

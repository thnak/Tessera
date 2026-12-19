// SPDX-License-Identifier: MIT

#include "tessera/rendering/gpu/clip_shapes.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/scene/node_clip.hpp"

namespace tessera::ui {

namespace rhi = rendering::rhi;

bool NodeClip::contains(float local_x, float local_y) const {
    using namespace rendering::gpu::clip;
    switch (kind) {
    case Kind::None:
        return true;
    case Kind::Ellipse: {
        const rhi::Rect box{x, y, width, height};
        return inside_ellipse(make_ellipse(box), local_x, local_y);
    }
    case Kind::RoundedRect: {
        ClipRecord record;
        record.kind = static_cast<std::uint32_t>(RecordKind::RoundedRect);
        record.x = x;
        record.y = y;
        record.width = width;
        record.height = height;
        for (int index = 0; index < 4; ++index) {
            record.radii[index] = radii[index];
        }
        return inside_rounded_rect(record, local_x, local_y);
    }
    case Kind::Polygon: {
        if (vertices.size() < 3) {
            return false; // a degenerate polygon has no area, like the renderer's record
        }
        ClipRecord record;
        record.kind = static_cast<std::uint32_t>(RecordKind::Polygon);
        record.flags = flags;
        record.vertex_count = static_cast<std::uint32_t>(vertices.size());
        return inside_polygon(record, vertices, local_x, local_y);
    }
    }
    return true;
}

} // namespace tessera::ui

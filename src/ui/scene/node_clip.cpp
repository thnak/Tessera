// SPDX-License-Identifier: MIT

#include "tessera/rendering/gpu/clip_shapes.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/scene/node_clip.hpp"

#include <algorithm>
#include <cstdint>
#include <iterator>
#include <memory>
#include <span>
#include <utility>

namespace tessera::ui {

namespace rhi = rendering::rhi;

void NodeClip::set_vertices(std::span<const rendering::gpu::clip::ClipVertex> vertices) {
    std::unique_ptr<rendering::gpu::clip::ClipVertex[]> copy;
    if (!vertices.empty()) {
        copy = std::make_unique<rendering::gpu::clip::ClipVertex[]>(vertices.size());
        std::ranges::copy(vertices, copy.get());
    }
    vertices_ = std::move(copy);
    vertex_count_ = static_cast<std::uint32_t>(vertices.size());
}

bool NodeClip::same_shape(const NodeClip& other) const noexcept {
    return kind == other.kind && clips_overflow == other.clips_overflow && x == other.x &&
           y == other.y && width == other.width && height == other.height && flags == other.flags &&
           std::equal(std::begin(radii), std::end(radii), std::begin(other.radii)) &&
           std::ranges::equal(vertices(), other.vertices(), [](const auto& a, const auto& b) {
               return a.x == b.x && a.y == b.y;
           });
}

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
        if (vertex_count_ < 3) {
            return false; // a degenerate polygon has no area, like the renderer's record
        }
        ClipRecord record;
        record.kind = static_cast<std::uint32_t>(RecordKind::Polygon);
        record.flags = flags;
        record.vertex_count = vertex_count_;
        return inside_polygon(record, vertices(), local_x, local_y);
    }
    }
    return true;
}

} // namespace tessera::ui

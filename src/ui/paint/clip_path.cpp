// SPDX-License-Identifier: MIT
//
// Adapter from the typed `clip-path` basic-shape value (ADR-085 slice 7) to the paint pass's
// resolved shape. The grammar itself lives in `src/ui/style/values/clip_path_values.cpp`, parsed
// once at prepare or an inline setter; this file only resolves percentages against the reference
// box.

#include "tessera/foundation/value/parse_counters.hpp"
#include "tessera/foundation/value/value_codec.hpp"
#include "tessera/ui/paint/clip_path.hpp"

#include <algorithm>
#include <cmath>
#include <vector>

namespace tessera::ui::paint::detail {
namespace {

float resolve_length(const style::ClipPathLength& length, float reference) {
    return length.percent ? length.value * reference * 0.01f : length.value;
}

} // namespace

ClipShape resolve_clip_path_value(const style::ClipPathValue& value,
                                  const rendering::rhi::Rect& box, bool& unsupported) {
    unsupported = false;
    ClipShape shape;
    const auto& length = value.lengths;
    switch (value.kind) {
    case style::ClipPathValue::Kind::None:
        return shape;
    case style::ClipPathValue::Kind::Inset: {
        shape.kind = ClipShape::Kind::Inset;
        shape.inset_top = resolve_length(length[0], box.height);
        shape.inset_right = resolve_length(length[1], box.width);
        shape.inset_bottom = resolve_length(length[2], box.height);
        shape.inset_left = resolve_length(length[3], box.width);
        const float reference = std::min(box.width, box.height);
        shape.radius_tl = resolve_length(length[4], reference);
        shape.radius_tr = resolve_length(length[5], reference);
        shape.radius_br = resolve_length(length[6], reference);
        shape.radius_bl = resolve_length(length[7], reference);
        return shape;
    }
    case style::ClipPathValue::Kind::Circle: {
        shape.kind = ClipShape::Kind::Circle;
        const float radius = resolve_length(length[0], std::min(box.width, box.height));
        shape.radius_x = radius;
        shape.radius_y = radius;
        shape.center_x = box.x + resolve_length(length[1], box.width);
        shape.center_y = box.y + resolve_length(length[2], box.height);
        return shape;
    }
    case style::ClipPathValue::Kind::Ellipse: {
        shape.kind = ClipShape::Kind::Ellipse;
        shape.radius_x = resolve_length(length[0], box.width);
        shape.radius_y = resolve_length(length[1], box.height);
        shape.center_x = box.x + resolve_length(length[2], box.width);
        shape.center_y = box.y + resolve_length(length[3], box.height);
        return shape;
    }
    case style::ClipPathValue::Kind::Polygon: {
        shape.kind = ClipShape::Kind::Polygon;
        shape.even_odd = value.even_odd;
        shape.vertices.reserve(value.vertex_count / 2);
        for (std::size_t index = 0; index + 1 < value.vertex_count; index += 2) {
            const style::ClipPathLength x = value.vertex(index);
            const style::ClipPathLength y = value.vertex(index + 1);
            shape.vertices.push_back(rendering::gpu::clip::ClipVertex{
                box.x + resolve_length(x, box.width), box.y + resolve_length(y, box.height)});
        }
        return shape;
    }
    }
    return shape;
}

ClipPathParse clip_path_from_text(std::string_view value, const rendering::rhi::Rect& box) {
    tessera::ui::style::count_parse(tessera::ui::style::ParseKind::Length);
    ClipPathParse result;
    const style::ClipPathValueResult parsed = style::clip_path_value_from_text(value);
    if (parsed.invalid) {
        result.invalid = true;
        return result;
    }
    if (parsed.unsupported) {
        result.unsupported = true;
        return result;
    }
    bool unsupported = false;
    result.shape = resolve_clip_path_value(parsed.value, box, unsupported);
    result.unsupported = unsupported;
    return result;
}

rendering::gpu::clip::ClipRecord to_clip_record(const ClipShape& shape,
                                                const rendering::rhi::Rect& box) {
    rendering::gpu::clip::ClipRecord record;
    switch (shape.kind) {
    case ClipShape::Kind::None:
        return record;
    case ClipShape::Kind::Circle:
    case ClipShape::Kind::Ellipse: {
        record.kind = static_cast<std::uint32_t>(rendering::gpu::clip::RecordKind::Ellipse);
        record.x = shape.center_x - shape.radius_x;
        record.y = shape.center_y - shape.radius_y;
        record.width = shape.radius_x * 2.0f;
        record.height = shape.radius_y * 2.0f;
        return record;
    }
    case ClipShape::Kind::Polygon: {
        record.kind = static_cast<std::uint32_t>(rendering::gpu::clip::RecordKind::Polygon);
        record.flags = shape.even_odd ? rendering::gpu::clip::kRecordFlagEvenOdd : 0U;
        record.vertex_count = static_cast<std::uint32_t>(shape.vertices.size());
        if (shape.vertices.empty()) {
            return record;
        }
        float min_x = shape.vertices.front().x;
        float max_x = min_x;
        float min_y = shape.vertices.front().y;
        float max_y = min_y;
        for (const rendering::gpu::clip::ClipVertex& vertex : shape.vertices) {
            min_x = std::min(min_x, vertex.x);
            max_x = std::max(max_x, vertex.x);
            min_y = std::min(min_y, vertex.y);
            max_y = std::max(max_y, vertex.y);
        }
        record.x = min_x;
        record.y = min_y;
        record.width = max_x - min_x;
        record.height = max_y - min_y;
        return record;
    }
    case ClipShape::Kind::Inset: {
        record.kind = static_cast<std::uint32_t>(rendering::gpu::clip::RecordKind::RoundedRect);
        record.x = box.x + shape.inset_left;
        record.y = box.y + shape.inset_top;
        record.width = box.width - shape.inset_left - shape.inset_right;
        record.height = box.height - shape.inset_top - shape.inset_bottom;
        if (record.width <= 0.0f || record.height <= 0.0f) {
            record.width = 0.0f;
            record.height = 0.0f;
            return record;
        }
        const float limit = std::min(record.width, record.height) * 0.5f;
        const auto clamp_radius = [limit](float radius) {
            return std::clamp(radius, 0.0f, std::max(limit, 0.0f));
        };
        record.radii[0] = clamp_radius(shape.radius_tl);
        record.radii[1] = clamp_radius(shape.radius_tr);
        record.radii[2] = clamp_radius(shape.radius_br);
        record.radii[3] = clamp_radius(shape.radius_bl);
        return record;
    }
    }
    return record;
}

} // namespace tessera::ui::paint::detail

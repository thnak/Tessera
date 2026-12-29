// SPDX-License-Identifier: MIT
//
// The `clip-path` resolution of one node (issue #615): parse the computed value against the
// painted rect and map the shape into device space. Split out of paint_properties.cpp, which
// holds the style-derived facts and was at the file-size limit.

#include "paint_properties.hpp"
#include "tessera/foundation/value/sampled_paint_values.hpp"
#include "tessera/foundation/value/value_codec.hpp"
#include "tessera/ui/paint/clip_path.hpp"

#include <cmath>
#include <utility>
#include <variant>

namespace tessera::ui::paint::detail {

namespace {

// Maps a parsed shape (already in frame-local sink coordinates: percentages resolved against
// the painted rect) into device space through an axis-scale or quarter-turn frame, exactly the
// frames `device_clip` can represent a rounded rect in. Polygon vertices map exactly under any
// affine frame; only the record's bounding box needs the axis restriction. An ellipse's centre
// maps and its radii scale per axis (a quarter turn swaps them). Nullopt for any other frame:
// the shape paints unclipped rather than wrong, the overflow clip's precedent.
std::optional<ShapeClipDraw> map_shape_frame(ShapeClipDraw draw, const Frame& frame) {
    if (!frame.active) {
        return draw;
    }
    const rhi::Mat3& m = frame.world;
    constexpr float kEpsilon = 1.0e-4f;
    const bool axis_scale = std::abs(m.m[1]) < kEpsilon && std::abs(m.m[3]) < kEpsilon;
    const bool quarter_turn = std::abs(m.m[0]) < kEpsilon && std::abs(m.m[4]) < kEpsilon;
    if (!axis_scale && !quarter_turn) {
        return std::nullopt;
    }
    rendering::gpu::clip::ClipRecord& record = draw.record;
    const rhi::Rect box =
        transformed_aabb(m, rhi::Rect{record.x, record.y, record.width, record.height});
    const float sx = std::sqrt(std::abs(m.m[0] * m.m[0] + m.m[1] * m.m[1]));
    const float sy = std::sqrt(std::abs(m.m[3] * m.m[3] + m.m[4] * m.m[4]));
    using Kind = rendering::gpu::clip::RecordKind;
    if (static_cast<Kind>(record.kind) == Kind::Ellipse) {
        const float cx = record.x + record.width * 0.5f;
        const float cy = record.y + record.height * 0.5f;
        float ncx = 0.0f;
        float ncy = 0.0f;
        m.transform_point(cx, cy, ncx, ncy);
        const float rx = record.width * 0.5f * (quarter_turn ? sy : sx);
        const float ry = record.height * 0.5f * (quarter_turn ? sx : sy);
        record.x = ncx - rx;
        record.y = ncy - ry;
        record.width = 2.0f * rx;
        record.height = 2.0f * ry;
    } else {
        record.x = box.x;
        record.y = box.y;
        record.width = box.width;
        record.height = box.height;
        if (static_cast<Kind>(record.kind) == Kind::RoundedRect) {
            // Quarter turns permute the corners; axis scales only scale the radii. The parser
            // fills radii[0..3] (circular corners), so a quarter turn stays circular-corner.
            float radii[4] = {record.radii[0], record.radii[1], record.radii[2], record.radii[3]};
            float mapped[4];
            if (quarter_turn) {
                // The (m[1], m[0]) signs select the turn; corners rotate with the box.
                const int turn = (m.m[1] > 0.0f ? 1 : 0) + (m.m[0] > 0.0f ? 2 : 0);
                for (int i = 0; i < 4; ++i) {
                    mapped[i] = radii[(i + turn) % 4];
                }
            } else {
                for (int i = 0; i < 4; ++i) {
                    mapped[i] = radii[i];
                }
            }
            const float scale = std::sqrt(std::abs(m.m[0] * m.m[4] - m.m[1] * m.m[3]));
            for (int i = 0; i < 4; ++i) {
                record.radii[i] = mapped[i] * scale;
            }
        }
    }
    for (rendering::gpu::clip::ClipVertex& vertex : draw.vertices) {
        float nx = 0.0f;
        float ny = 0.0f;
        m.transform_point(vertex.x, vertex.y, nx, ny);
        vertex.x = nx;
        vertex.y = ny;
    }
    return draw;
}

} // namespace

std::optional<ShapeClipDraw> elliptical_clip_draw(const EllipticalRadius& radius,
                                                  const rhi::Rect& rect, const Frame& frame) {
    using Kind = rendering::gpu::clip::RecordKind;
    ShapeClipDraw draw;
    rendering::gpu::clip::ClipRecord& record = draw.record;
    record.x = rect.x;
    record.y = rect.y;
    record.width = rect.width;
    record.height = rect.height;
    // A full ellipse uses the ellipse record, whose anti-aliasing follows the curve.
    constexpr float kHalfTolerance = 0.25f;
    const bool whole = radius.x >= rect.width * 0.5f - kHalfTolerance &&
                       radius.y >= rect.height * 0.5f - kHalfTolerance;
    record.kind = static_cast<std::uint32_t>(whole ? Kind::Ellipse : Kind::RoundedRect);
    std::optional<ShapeClipDraw> mapped = map_shape_frame(std::move(draw), frame);
    if (!mapped || whole) {
        return mapped;
    }
    float scale_x = radius.x;
    float scale_y = radius.y;
    if (frame.active) {
        const rhi::Mat3& m = frame.world;
        const float sx = std::sqrt(m.m[0] * m.m[0] + m.m[1] * m.m[1]);
        const float sy = std::sqrt(m.m[3] * m.m[3] + m.m[4] * m.m[4]);
        const bool quarter_turn = std::abs(m.m[0]) < 1.0e-4f && std::abs(m.m[4]) < 1.0e-4f;
        scale_x = quarter_turn ? radius.y * sy : radius.x * sx;
        scale_y = quarter_turn ? radius.x * sx : radius.y * sy;
    }
    for (int index = 0; index < 4; ++index) {
        mapped->record.radii[index] = scale_x;
        mapped->record.radii[4 + index] = scale_y;
    }
    return mapped;
}

std::optional<ShapeClipDraw> clip_path_draw(const style::ComputedStyle& style,
                                            const rhi::Rect& rect, const Frame& frame) {
    if (!parsed_paint_style(style).has_clip_path) {
        return std::nullopt;
    }
    ClipShape shape;
    const style::ClipPathValue* typed_ref = nullptr;
    if (const auto* overlay = style.paint_overlay(); overlay != nullptr && overlay->clip_path) {
        typed_ref = &*overlay->clip_path;
    } else if (const auto* aggregate = style.aggregate(style::PropertyId::ClipPath)) {
        typed_ref = std::get_if<style::ClipPathValue>(aggregate);
    }
    if (typed_ref != nullptr) {
        bool unsupported = false;
        shape = resolve_clip_path_value(*typed_ref, rect, unsupported);
        if (unsupported) {
            return std::nullopt;
        }
    }
    if (typed_ref == nullptr && shape.is_none()) {
        // Raw/hole fallback (`var()`, `calc()`, an unsupported form): parse once for the value.
        const style::StyleValue text = style.keyword_or_raw(style::PropertyId::ClipPath);
        if (text == nullptr) {
            return std::nullopt;
        }
        const style::ClipPathValueResult parsed = style::clip_path_value_from_text(*text);
        if (parsed.invalid || parsed.unsupported || parsed.value.is_none()) {
            return std::nullopt;
        }
        bool unsupported = false;
        shape = resolve_clip_path_value(parsed.value, rect, unsupported);
        if (unsupported || shape.is_none()) {
            return std::nullopt;
        }
    }
    ShapeClipDraw draw;
    draw.record = to_clip_record(shape, rect);
    draw.vertices = shape.vertices;
    return map_shape_frame(std::move(draw), frame);
}

namespace {

NodeClip degrade_polygon(const ClipShape& shape) {
    // The renderer's rule: a polygon over the vertex limit clips to its bounding box.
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
    NodeClip out;
    out.kind = NodeClip::Kind::RoundedRect;
    out.x = min_x;
    out.y = min_y;
    out.width = max_x - min_x;
    out.height = max_y - min_y;
    return out;
}

} // namespace

std::optional<NodeClip> clip_path_shape(const style::ComputedStyle& style, const rhi::Rect& box) {
    if (!parsed_paint_style(style).has_clip_path) {
        return std::nullopt;
    }
    const rendering::rhi::Rect reference{0.0f, 0.0f, box.width, box.height};
    ClipShape shape;
    const style::ClipPathValue* typed_ref = nullptr;
    if (const auto* overlay = style.paint_overlay(); overlay != nullptr && overlay->clip_path) {
        typed_ref = &*overlay->clip_path;
    } else if (const auto* aggregate = style.aggregate(style::PropertyId::ClipPath)) {
        typed_ref = std::get_if<style::ClipPathValue>(aggregate);
    }
    if (typed_ref != nullptr) {
        bool unsupported = false;
        shape = resolve_clip_path_value(*typed_ref, reference, unsupported);
        if (unsupported || shape.is_none()) {
            return std::nullopt;
        }
    }
    if (typed_ref == nullptr && shape.is_none()) {
        // Raw/hole fallback, as in `clip_path_draw`.
        const style::StyleValue text = style.keyword_or_raw(style::PropertyId::ClipPath);
        if (text == nullptr) {
            return std::nullopt;
        }
        const style::ClipPathValueResult parsed = style::clip_path_value_from_text(*text);
        if (parsed.invalid || parsed.unsupported || parsed.value.is_none()) {
            return std::nullopt;
        }
        bool unsupported = false;
        shape = resolve_clip_path_value(parsed.value, reference, unsupported);
        if (unsupported || shape.is_none()) {
            return std::nullopt;
        }
    }
    NodeClip out;
    switch (shape.kind) {
    case ClipShape::Kind::None:
        return std::nullopt;
    case ClipShape::Kind::Inset: {
        out.kind = NodeClip::Kind::RoundedRect;
        out.x = shape.inset_left;
        out.y = shape.inset_top;
        out.width = std::max(0.0f, box.width - shape.inset_left - shape.inset_right);
        out.height = std::max(0.0f, box.height - shape.inset_top - shape.inset_bottom);
        const float limit = std::min(out.width, out.height) * 0.5f;
        out.radii[0] = std::min(shape.radius_tl, limit);
        out.radii[1] = std::min(shape.radius_tr, limit);
        out.radii[2] = std::min(shape.radius_br, limit);
        out.radii[3] = std::min(shape.radius_bl, limit);
        return out;
    }
    case ClipShape::Kind::Circle:
    case ClipShape::Kind::Ellipse:
        out.kind = NodeClip::Kind::Ellipse;
        out.x = shape.center_x - shape.radius_x;
        out.y = shape.center_y - shape.radius_y;
        out.width = shape.radius_x * 2.0f;
        out.height = shape.radius_y * 2.0f;
        return out;
    case ClipShape::Kind::Polygon:
        if (shape.vertices.size() > rendering::gpu::clip::kMaxPolygonVertices) {
            return degrade_polygon(shape);
        }
        out.kind = NodeClip::Kind::Polygon;
        out.flags = shape.even_odd ? rendering::gpu::clip::kRecordFlagEvenOdd : 0U;
        out.set_vertices(shape.vertices);
        if (!shape.vertices.empty()) {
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
            out.x = min_x;
            out.y = min_y;
            out.width = max_x - min_x;
            out.height = max_y - min_y;
        }
        return out;
    }
    return std::nullopt;
}

} // namespace tessera::ui::paint::detail

// SPDX-License-Identifier: MIT
//
// The `clip-path` resolution of one node (issue #615): parse the computed value against the
// painted rect and map the shape into device space. Split out of paint_properties.cpp, which
// holds the style-derived facts and was at the file-size limit.

#include "paint_properties.hpp"
#include "tessera/ui/paint/clip_path.hpp"

#include <cmath>
#include <utility>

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

std::optional<ShapeClipDraw> clip_path_draw(const style::ComputedStyle& style,
                                            const rhi::Rect& rect, const Frame& frame) {
    if (!parsed_paint_style(style).has_clip_path) {
        return std::nullopt;
    }
    const style::StyleValue text = style.find_normalized("clip-path");
    if (text == nullptr) {
        return std::nullopt;
    }
    const ClipPathParse parsed = parse_clip_path(*text, rect);
    if (parsed.invalid || parsed.unsupported || parsed.shape.is_none()) {
        return std::nullopt;
    }
    ShapeClipDraw draw;
    draw.record = to_clip_record(parsed.shape, rect);
    draw.vertices = parsed.shape.vertices;
    return map_shape_frame(std::move(draw), frame);
}

} // namespace tessera::ui::paint::detail

// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/path/path_model.hpp"
#include "tessera/rendering/rhi/geometry.hpp"

#include <cstdint>
#include <optional>
#include <span>

namespace tessera::ui::paint {

namespace rhi = tessera::rendering::rhi;

// One resolved path draw for a foreign (mode-(a)) painter (issue #1723): a borrowed span of
// vector segments in absolute paint coordinates, plus the solid fill and/or stroke to paint it
// with. The segments borrow for the duration of PaintSink::draw_path; a sink that records the
// draw (the per-node/subtree paint cache) copies them. `rect` is the geometry's bounding box in
// the same coordinates (damage clipping and cache replay bounds), already including any stroke
// reach the caller wants covered.
//
// Geometry is the renderer's existing path seam (rendering::path::PathShape): both fill rules
// (non_zero and even_odd), closed sub-paths, and stroke caps/joins the rasterizers support. A
// sink without a path backend (or without the rasterizer resources a path draw needs) treats the
// draw as a documented no-op, exactly like a vector draw on a sink built without vector resources.
struct PathDraw {
    rhi::Rect rect;
    std::span<const rendering::path::PathSegment> segments;
    rendering::path::FillRule fill_rule = rendering::path::FillRule::non_zero;
    std::optional<rhi::Color> fill;
    std::optional<rhi::Color> stroke_color;
    float stroke_width = 0.0f; // > 0 selects the stroke; the cap/join defaults below apply
    rendering::path::LineCap stroke_cap = rendering::path::LineCap::butt;
    rendering::path::LineJoin stroke_join = rendering::path::LineJoin::miter;
    float stroke_miter_limit = 4.0f;
    // Cache identity for the GPU sink's texture cache: path_id namespaces the geometry and
    // path_version must change whenever the segments change (the texture cache cannot detect a
    // geometry change by itself). The CPU sink rasterizes per draw and ignores both.
    std::uint64_t path_id = 0;
    std::uint32_t path_version = 0;
};

} // namespace tessera::ui::paint

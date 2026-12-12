// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/gpu/clip_records.hpp"

#include <cstdint>
#include <vector>

namespace tessera::ui {

// The hit-test half of a node's `clip-path` (issue #615): the parsed basic shape, resolved
// against the node's border box in box-local coordinates (origin at the box's top-left, the
// space `Node::hit_test_local` works in). Stored in its own `NodeParts` slot so a node with no
// clip pays nothing; `sync_scene_style` rewrites it whenever the computed style or the box
// changes (percentages re-resolve). `kind` is absent for a plain node: the default shape
// contains every point, which is the unclipped rule.
//
// Vertices are owned so a polygon outlives the style string it was parsed from; over-limit
// polygons (>256 vertices) degrade to their bounding box, the renderer's conservative rule.
struct NodeClip {
    enum class Kind : std::uint8_t { None, RoundedRect, Ellipse, Polygon };

    Kind kind = Kind::None;
    // Bounding box in box-local pixels (the shape's own extent; for an ellipse the box the
    // radii came from, for a polygon the vertex bounds).
    float x = 0.0f;
    float y = 0.0f;
    float width = 0.0f;
    float height = 0.0f;
    // RoundedRect: TL, TR, BR, BL corner radii (circular corners, as `clip_path` parses them).
    float radii[4] = {};
    // Ellipse: radii (width/2, height/2 by the bounding box).
    // Polygon: `even_odd` selects the fill rule; flags mirror the renderer's record.
    std::uint32_t flags = 0;
    std::vector<rendering::gpu::clip::ClipVertex> vertices;

    [[nodiscard]] bool is_none() const noexcept {
        return kind == Kind::None;
    }

    // True when the box-local point is inside the shape (the renderer's hard rule).
    [[nodiscard]] bool contains(float local_x, float local_y) const;
};

} // namespace tessera::ui

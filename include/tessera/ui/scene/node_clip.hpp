// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/gpu/clip_records.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <span>

namespace tessera::ui {

// The hit-test half of a node's `clip-path` (issue #615): the parsed basic shape, resolved
// against the node's border box in box-local coordinates (origin at the box's top-left, the
// space `Node::hit_test_local` works in). Stored in its own `NodeParts` slot so a node with no
// clip pays nothing; `sync_scene_style` rewrites it whenever the computed style or the box
// changes (percentages re-resolve). `kind` is absent for a plain node: the default shape
// contains every point, which is the unclipped rule.
//
// Vertices are owned so a polygon outlives the style string it was parsed from; over-limit
// polygons (>256 vertices) degrade to their bounding box, the renderer's conservative rule. They
// are a plain array and a count, not a `std::vector`: the record lives in a 64-byte slot of the
// node's block, and a vector is 32 bytes instead of 24 with MSVC's Debug iterator checks, which
// would make the record 72 bytes there and overlap the next slot.
struct NodeClip {
    enum class Kind : std::uint8_t { None, RoundedRect, Ellipse, Polygon };

    Kind kind = Kind::None;
    // `overflow` other than `visible` on a node that does not scroll: like paint, the hit walk
    // keeps descendants inside the border box. Independent of `kind`.
    bool clips_overflow = false;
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

    // Polygon only: the owned vertex run, replaced as a whole.
    [[nodiscard]] std::span<const rendering::gpu::clip::ClipVertex> vertices() const noexcept {
        return {vertices_.get(), vertices_ ? vertex_count_ : std::size_t{0}};
    }
    void set_vertices(std::span<const rendering::gpu::clip::ClipVertex> vertices);

    [[nodiscard]] bool is_none() const noexcept {
        return kind == Kind::None && !clips_overflow;
    }

    // True when the box-local point is inside the shape (the renderer's hard rule).
    [[nodiscard]] bool contains(float local_x, float local_y) const;

    // Exact equality: the same kind, box, radii, flags and vertices.
    [[nodiscard]] bool same_shape(const NodeClip& other) const noexcept;

private:
    std::unique_ptr<rendering::gpu::clip::ClipVertex[]> vertices_;
    std::uint32_t vertex_count_ = 0;
};

} // namespace tessera::ui

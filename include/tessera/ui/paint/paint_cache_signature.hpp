// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

#include <cstdint>

namespace tessera::ui::paint {

// Everything that can change what one node emits, excluding the computed style (the node's dirty
// flags) and the PaintData payload (compared by value).
struct PaintCacheSignature {
    NodeId node = 0;

    // Paint-relevant node state read without resolving style.
    rhi::Rect bounds;
    rhi::Mat3 transform;
    bool scrollable_x = false;
    bool scrollable_y = false;
    float scroll_x = 0.0f;
    float scroll_y = 0.0f;
    float scrollport_left = 0.0f;
    float scrollport_top = 0.0f;
    float scrollport_right = 0.0f;
    float scrollport_bottom = 0.0f;

    // Sink-space mapping the record's coordinates were produced in.
    bool interpolated = false;
    rhi::Mat3 painted_world;
    bool frame_active = false;
    rhi::Mat3 frame_inverse;
    bool sink_supports_transform = false;
    rhi::Rect paint_rect;

    // Active clip stack entering the node.
    std::uint64_t clip_hash = 0;
    std::uint32_t clip_depth = 0;

    // Effective opacity inherited from the ancestors (the product of their `opacity` values,
    // excluding this node's own). Floats are compared by IEEE bit pattern: a record's colours are
    // replayed verbatim, so an ancestor fade must never hit a record folded with another product.
    std::uint32_t opacity_bits = 0;

    // Context inputs that change emitted values.
    std::uint32_t metrics_source_id = 0;
    std::uint32_t device_scale_bits = 0;
    bool reduce_effects = false;
    // Responsive image (#1299): the selected candidate (0 = no list), the snapshot it was chosen
    // under, and the layout width a `w` descriptor used, so any of those changing misses.
    std::uint64_t image_selection = 0;
    std::uint64_t media_fingerprint = 0;
    std::uint32_t image_layout_bits = 0;
    // Glass (issue #244): high-contrast mode suppresses `backdrop-filter` and the two limits change
    // the emitted sigma / half-resolution decision, so all three key as `reduce_effects` does.
    bool high_contrast = false;
    // PaintContext::lcd_text: a recorded text op carries `TextDraw::lcd`, so the other misses.
    bool lcd_text = false;
    // PaintContext::isolate_group_opacity on a layer sink: the layer op and opacity fold differ, so
    // either value must miss the other's record.
    bool isolate_groups = false;
    // The node paints inside an isolated layer: its text stays grayscale and the opacity bits alone
    // cannot tell, so a record made with LCD eligibility must not replay there.
    bool in_layer = false;
    float glass_max_blur_radius = 0.0f;
    std::uint64_t glass_max_backdrop_area = 0;
    // A list item's ordered-marker counter (its place among the parent's items, moved by `start`,
    // `reversed` and the item's `value`); `list_item` is false for every other node.
    std::int32_t list_ordinal = 0;
    bool list_item = false;
    // The sink applies `clip-path` shapes: a record made with one must not replay on a sink
    // that drops them (and vice versa).
    bool sink_supports_shape_clip = false;
};

// Seed of the deterministic FNV-1a clip-stack fingerprint. A paint starts from this value; every
// pushed clip is folded in with extend_paint_clip_hash().
inline constexpr std::uint64_t kPaintClipHashSeed = 1469598103934665603ull;

// Exact signature equality (floats by value, so NaN never matches): shared with the subtree draw
// list, whose root key is a PaintCacheSignature.
[[nodiscard]] bool same_paint_signature(const PaintCacheSignature& lhs,
                                        const PaintCacheSignature& rhs);

} // namespace tessera::ui::paint

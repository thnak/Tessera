// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/text/font_feature_values.hpp"
#include "tessera/ui/text/hit_test.hpp"

#include <cstddef>
#include <optional>

namespace tessera::ui::paint {

// Touch selection handles (issue #1326 tail, G-02 in text-editing-v1/detail-design.md): the grab
// dot paint draws below a selection endpoint and the hit test the bridge runs against it. The
// visual is a 12 dp circle; the touch target is the platform's 44 dp (22 dp radius) square, which
// is what a caller compares against so a finger need not land on the dot itself. The center sits
// `gap + radius` below the endpoint's line box, the same geometry paint and the bridge resolve.
inline constexpr float kSelectionHandleRadius = 6.0f;
inline constexpr float kSelectionHandleGap = 2.0f;
inline constexpr float kSelectionHandleTouchRadius = 22.0f;
static_assert(kSelectionHandleRadius == ui::kSelectionHandleReachSide &&
                  kSelectionHandleGap + 2.0f * kSelectionHandleRadius ==
                      ui::kSelectionHandleReachBelow,
              "damage's handle reach (paint_data.hpp) must cover the dot paint draws");

// The grab dot's center for an endpoint whose caret box `caret` paint resolved (the box is in the
// same coordinates the painted lines use). Both endpoints hang below their line, so start and end
// handles of a one-line selection sit on the same baseline and never overlap the glyphs.
[[nodiscard]] inline CaretBox selection_handle_box(const CaretBox& caret) {
    const float diameter = kSelectionHandleRadius * 2.0f;
    return CaretBox{caret.x + caret.width * 0.5f - kSelectionHandleRadius,
                    caret.y + caret.height + kSelectionHandleGap, diameter, diameter};
}

// Where the caret of a text node sits, and which byte a point lands on. They resolve the content
// box, wrap decision, vertical centring and line alignment the way `paint_text_lines` does, so
// the caret box is the rectangle paint draws the caret at and a hit is the byte the user sees
// under the pointer. `rect` is the node's border box in the coordinates the paint pass used (the
// canvas passes `world_bounds()`); `source` null means the deterministic stub, which is what a
// paint without a font uses.
//
// All three return nothing when the node carries no text payload or has no room for text.

// `byte_offset` is clamped to the text. The box is in `rect`'s coordinates: `x`/`y` the caret's
// top-left, `width` its painted thickness at `device_scale`, `height` its line's height. The
// optional `feature_values` table resolves a named `font-variant-alternates` argument exactly as
// the paint pass did (issue #1011); null leaves names unresolved.
[[nodiscard]] std::optional<CaretBox>
text_field_caret_box(const Node& node, const style::ComputedStyle& style, const rhi::Rect& rect,
                     std::size_t byte_offset, const PaintTextMetricsSource* source,
                     float device_scale,
                     const style::FontFeatureValuesTable* feature_values = nullptr);

// The caret position (grapheme-cluster boundary) nearest to `(x, y)`, in `rect`'s coordinates. A
// point above or below the text snaps to the first or last line, one left or right of it to that
// line's ends, which is what a drag that leaves the field needs.
[[nodiscard]] std::optional<text::TextHit>
text_field_hit(const Node& node, const style::ComputedStyle& style, const rhi::Rect& rect, float x,
               float y, const PaintTextMetricsSource* source,
               const style::FontFeatureValuesTable* feature_values = nullptr);

// The same point-to-caret hit for static text (issue #1326 slice 2): the identical content-box
// resolution as `text_field_hit` - padding, wrap, vertical centring, per-line alignment and
// baseline shift - minus the editable single-line horizontal window, which static text never
// scrolls. A centred label therefore hits the glyph paint actually drew under the point, and a
// caller feeding a selection controller gets byte offsets in the node's text with no second
// derivation of the alignment math.
[[nodiscard]] std::optional<text::TextHit>
text_node_hit(const Node& node, const style::ComputedStyle& style, const rhi::Rect& rect, float x,
              float y, const PaintTextMetricsSource* source,
              const style::FontFeatureValuesTable* feature_values = nullptr);

} // namespace tessera::ui::paint

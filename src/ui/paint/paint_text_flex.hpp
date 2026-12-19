// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/paint/text_layout_cache.hpp"
#include "tessera/ui/scene/element_kind.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cstddef>
#include <optional>
#include <string_view>

namespace tessera::ui {

// A `Text` leaf with `display: flex` has its text as the one anonymous flex item, which a browser
// centres with `justify-content` / `align-items` (`<span style="display:flex;align-items:center;
// justify-content:center">1</span>`, the step badge of the showcase). The node has no child box for
// layout to place, so paint applies the same two axes to its own line box.
struct FlexTextCentering {
    bool horizontal = false;
    bool vertical = false;
};

// Paint's wrap decision for a text node: `paint_wraps` and a wrapping `white-space`, except that a
// default-wrapping `Text` whose text measures one line at the content width does not wrap. Layout
// decided the line count, and a box height is not a proxy for it: layout can measure a wrapped
// text and then have the parent shrink its box (issue #1252 item 3). An exact-fit label ("Primary"
// in its own measured width) must not wrap in paint when the two metric paths round a hair apart.
[[nodiscard]] bool text_wraps(ElementKind element_kind, const PaintData& data,
                              text::WhiteSpace white_space,
                              const paint::PaintTextMetricsSource& metrics,
                              const text::TextStyle& style, float content_width,
                              float content_height, paint::TextLayoutCache* layout_cache = nullptr);

// The resolved horizontal alignment of a text node's lines (`text-align`, logical keywords mirrored
// under RTL).
[[nodiscard]] PaintTextAlign computed_text_align(const style::ComputedStyle& style);

// The alignment of a paragraph's LAST line when `text-align: justify` is requested: no line is
// stretched in V1, so every line is already start-aligned (a browser's `justify` falls back the
// same way for its last line). `text-align-last: auto` (the initial value) returns nullopt so the
// first line keeps the ordinary alignment; an explicit value applies to the last line only.
[[nodiscard]] std::optional<PaintTextAlign>
computed_text_align_last(const style::ComputedStyle& style);

// The x origin of one painted line: the content box's left edge, advanced by the free space the
// line's alignment asks for. Layout's line breaking is never affected; only paint, caret and IME
// geometry read it, so all three agree on where a line starts.
[[nodiscard]] float aligned_line_x(PaintTextAlign align, float content_left, float content_width,
                                   float line_width);

// The horizontal scroll a single-line editable field paints with (its `TextDecoration::scroll_x`
// made consistent): the stored offset clamped to `[0, max(0, line width - content width)]`, and
// advanced just enough that the caret's x sits inside the content window. A caret already visible
// keeps the stored offset (typing does not jitter the text); a caret past the right edge scrolls
// only until it is back in view, so the text follows the caret as a browser's field does. Returns
// zero when the line fits, which keeps every fitting field byte-identical to the unscrollable
// behaviour. `caret_x` is the caret's offset from the line start (`caret_box`'s prefix advance).
// Shared by the decoration paint and `text_field_geometry`, so the painted caret, the IME anchor
// rect and a pointer hit all read the one window.
[[nodiscard]] float field_scroll_x(float stored_scroll_x, float caret_x, float line_width,
                                   float content_width);

// The alignment one line paints with: the paragraph alignment except for the last of `line_count`
// lines, which uses `last` when the caller resolved one.
[[nodiscard]] inline PaintTextAlign line_align(PaintTextAlign align,
                                               const std::optional<PaintTextAlign>& last,
                                               std::size_t index, std::size_t line_count) {
    return last.has_value() && line_count > 0 && index + 1 == line_count ? *last : align;
}

[[nodiscard]] FlexTextCentering flex_text_centering(ElementKind element_kind,
                                                    const style::ComputedStyle& style);

} // namespace tessera::ui

// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/detail/text_util.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/style/cascade.hpp"
#include "tessera/ui/style/style_value.hpp"

#include <cstdint>
#include <string>
#include <string_view>

#include <yoga/Yoga.h>

namespace tessera::ui::layout::detail {

// Lower-cases ASCII and trims whitespace of CSS keyword/number tokens.
[[nodiscard]] inline std::string lower(std::string_view value) {
    return ::tessera::detail::lower(value);
}
[[nodiscard]] inline std::string trim(std::string_view value) {
    return std::string(::tessera::detail::trim(value));
}

// True when `value` is non-null and equals `keyword` after trim + lower-casing. Allocation-free:
// `apply_style` asks this ~32 times per node, and the `lower(trim(...))` form it used to take
// allocated two `std::string`s per call - 64 allocations per node, per layout pass (issue #735).
[[nodiscard]] bool is_keyword(style::StyleValue value, std::string_view keyword);

// The same comparison for a value already in hand, without the null check.
[[nodiscard]] bool equals_keyword(std::string_view value, std::string_view keyword) noexcept;

// Parses a finite float token; false (value untouched) on anything else.
[[nodiscard]] bool parse_number(std::string_view text, float& value);

// `viewport` with `font_size` set to the element's own computed font size (px), the meaning of `em`
// in its layout lengths (issue #608).
[[nodiscard]] LayoutViewport with_element_font_size(const LayoutViewport& viewport,
                                                    const style::ComputedStyle& style);

// Maps the computed CSS declarations that Yoga understands onto `node` (display, flex, sizing,
// margin/padding/border, position, alignment, gap, ...). Unknown or invalid values are ignored.
void apply_style(YGNodeRef node, const style::ComputedStyle& style, const LayoutViewport& viewport);

// The content-box height of a table with an authored point `height` (the table box's, which
// excludes its captions: CSS 17.4), after `box-sizing`, padding and border; negative when the
// style is not a table or the height is not a point length. Such a table gets no Yoga height: the
// grid measure callback sizes the wrapper as this height plus the captions.
[[nodiscard]] float table_declared_content_height(const style::ComputedStyle& style,
                                                  const LayoutViewport& viewport);

// A block-level child with `width: auto` and an auto side margin (`margin: 0 auto`) fills its
// container, capped by `max-width`, and the auto margins take the rest, as in CSS. Yoga would
// shrink it to its content, so the fill is made explicit. Call after `apply_style`, for a child of
// a `display: block` parent, or for the root (which has the viewport as its container) (issue
// #611).
void apply_block_auto_margin_fill(YGNodeRef node, bool is_root);

// Rules for a child of a `display: block` parent, after `apply_style`: the auto-margin fill above,
// and no shrinking. A block child is not a flex item, so a short container never squeezes it (it
// overflows, as in a browser); the initial `flex-shrink: 1` applies only to real flex items.
void apply_block_child_style(YGNodeRef node, const style::ComputedStyle& style);

// How a parent sizes a child's inline axis, which decides what a size-contained child (zero wide
// when shrink-to-fit) gets instead: `Block` is a `display: block` parent (the full block rules
// above), `FlexColumn` a column flex container with `align-items: stretch` (issue #1028), where a
// child with `align-self: auto|stretch` fills the cross axis. Anything else is shrink-to-fit.
enum class ParentFill : std::uint8_t { None, Block, FlexColumn };

// Classifies a node's children, after `apply_style` ran on it.
[[nodiscard]] ParentFill parent_fill_of(YGNodeRef parent, const style::ComputedStyle& style);

// Applies the rules `fill` implies for a child, after `apply_style` ran on it.
void apply_parent_fill_style(YGNodeRef node, const style::ComputedStyle& style, ParentFill fill);

// The flex factors (`flex-grow`, `flex-shrink`) a `display: contents` ancestor itself declared, for
// the first real box below it. A contents box has no layout of its own, so Yoga lays its children
// out as items of the nearest boxed ancestor and reads the factors from those children: a factor
// the cascade aimed at the (now invisible) host - the common `.parent > * { flex-shrink: 0 }` -
// would otherwise be lost, and the item would take Yoga's default instead. Only factors the
// ancestor actually declared travel; a child that declares its own keeps it.
struct ParentFlex {
    float grow = 0.0f;
    float shrink = 0.0f;
    bool has_grow = false;
    bool has_shrink = false;
    [[nodiscard]] bool empty() const noexcept {
        return !has_grow && !has_shrink;
    }
    friend bool operator==(const ParentFlex& other, const ParentFlex& rhs) noexcept = default;
};

// The factors `style` itself declares (the same longhands `apply_style` reads).
[[nodiscard]] ParentFlex flex_factors_of(const style::ComputedStyle& style);

// Fills the factors `style` does not declare from `flex`, after `apply_style` ran.
void apply_parent_flex_style(YGNodeRef node, const style::ComputedStyle& style, ParentFlex flex);

// What a node's children inherit: a contents node forwards its own effective factors (its declared
// ones, or the inherited ones it did not declare) so host chains stay transparent; a boxed node
// consumes the inheritance, so its children inherit nothing.
[[nodiscard]] ParentFlex child_flex_of(const style::ComputedStyle& style, ParentFlex effective);

// The user-agent sheet's `align-self` for a control (Button): an inline-block in a block parent
// takes its own width, but a flex item of a flex container stretches like any other (Chrome
// blockifies it). The sheet cannot test the parent's display, so it writes this marker; the
// layout reads it as `auto` and `apply_block_child_style` turns it into `flex-start`.
inline constexpr std::string_view kInlineAlignSelf = "-tessera-inline";

// The root is at least the viewport tall and grows with its content (a document, not a fixed
// window): height auto, `min-height` the available height, unless the author set either.
void apply_root_min_height(YGNodeRef root, float available_height);

// Where a laid-out root starts horizontally: Yoga leaves a root's auto margins at zero, so the
// leftover width is split by hand (both auto: half, left only: all of it).
[[nodiscard]] float root_auto_margin_offset(YGNodeRef root, float available_width);

} // namespace tessera::ui::layout::detail

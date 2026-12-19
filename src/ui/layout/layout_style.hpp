// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

#include <yoga/Yoga.h>

namespace tessera::ui::layout::detail {

// Lower-cases ASCII and trims whitespace of CSS keyword/number tokens.
[[nodiscard]] inline std::string lower(std::string_view value) {
    return ::tessera::detail::lower(value);
}
[[nodiscard]] inline std::string trim(std::string_view value) {
    std::string out;
    out.assign(::tessera::detail::trim(value));
    return out;
}

// True when `value` is non-null and equals `keyword` after trim + lower-casing. Allocation-free:
// `apply_style` asks this ~32 times per node, and the `lower(trim(...))` form it used to take
// allocated two `std::string`s per call - 64 allocations per node, per layout pass (issue #735).
[[nodiscard]] bool is_keyword(style::StyleValue value, std::string_view keyword);

[[nodiscard]] bool equals_keyword(std::string_view value, std::string_view keyword) noexcept;

// One typed keyword read per property, shared by its comparisons; `text` is the raw fallback when
// the value is a hole or a hand-built style (ADR-085 slice 4).
struct KeywordRead {
    std::string_view typed;
    style::StyleValue text;

    [[nodiscard]] bool is(std::string_view keyword) const {
        if (!typed.empty()) {
            return typed == keyword;
        }
        return text != nullptr && equals_keyword(*text, keyword);
    }
};

[[nodiscard]] KeywordRead read_keyword(const style::ComputedStyle& style, style::PropertyId id);
[[nodiscard]] KeywordRead read_keyword(const style::ComputedStyle& style, const char* name);
[[nodiscard]] std::optional<float> number_property(const style::ComputedStyle& style,
                                                   const char* name);

// True when `style`'s effective value for `id` is `keyword`: reads the typed keyword when the
// cascade or registry default carries one (ADR-085 slice 4), else the text value.
[[nodiscard]] bool is_property_keyword(const style::ComputedStyle& style, style::PropertyId id,
                                       std::string_view keyword);

// The property's keyword text as a view: the typed keyword when the style carries one, else the
// raw/default text; null for a typed non-keyword value (no derived text view is built).
[[nodiscard]] style::StyleValue keyword_or_raw(const style::ComputedStyle& style,
                                               style::PropertyId id);

// The same comparison for a value already in hand, without the null check.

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
// grid measure callback sizes the wrapper as this height plus the captions. `containing_width`
// resolves a percentage padding side against the containing block's width (CSS 2.1 8.4); negative
// when the caller does not know it.
[[nodiscard]] float table_declared_content_height(const style::ComputedStyle& style,
                                                  const LayoutViewport& viewport,
                                                  float containing_width = -1.0f);

// The authored percentage of a table's `height`, or negative when the style is not a table or the
// height is not a non-negative percentage. Yoga resolves it against the containing block's height;
// the table box is that tall and the captions come on top (CSS 17.4), so the measure callback
// sizes the wrapper from the resolved content height (#1093).
[[nodiscard]] float table_percent_height(const style::ComputedStyle& style,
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

// The margins a `display: contents` ancestor itself declared, for the first real box below it -
// the margin half of the transparency above. Yoga splices a contents host's children into the
// nearest boxed ancestor and reads margins from those children, so spacing a sheet aims at the
// (now invisible) host - the `.row > * { margin-inline-end: … }` between controls, the
// `.section > * { margin-bottom: … }` between blocks - would otherwise vanish and the items pack
// touching. Only edges the ancestor actually declared travel, edge for edge; an edge the real box
// declares itself keeps the author's. Values are the parsed longhands, unresolved: a percentage
// stays a percentage (Yoga resolves it against the containing block) and `auto` stays `auto`, so
// the viewport context is applied where the margin is written, exactly as `apply_margin` does for
// the node's own. One edge per entry in `apply_margin`'s order (top, right, bottom, left,
// inline-start, inline-end): a kind tag and the full float value beside it (packing the kind into
// the float's bits would corrupt the exponent - found the hard way). The retained tree stores
// only a hash of these (`parent_margins_digest`), because the five cache-line groups are full -
// the same trade the style digest already makes.
struct ParentMargins {
    enum class Kind : std::uint8_t { Undeclared, Points, Percent, Auto };
    struct Edge {
        float value = 0.0f;
        Kind kind = Kind::Undeclared;
        friend bool operator==(const Edge& other, const Edge& rhs) noexcept = default;
    };
    Edge edge[6] = {};
    [[nodiscard]] bool empty() const noexcept {
        bool all_clear = true;
        for (const Edge& entry : edge) {
            all_clear = all_clear && (entry.kind == Kind::Undeclared);
        }
        return all_clear;
    }
    friend bool operator==(const ParentMargins& other, const ParentMargins& rhs) noexcept = default;
};

// The margins `style` itself declares, parsed against `viewport` (the same longhands and order
// `apply_margin` reads, physical edges first so a declared logical longhand still overrides the
// physical side it maps to).
[[nodiscard]] ParentMargins margins_of(const style::ComputedStyle& style,
                                       const LayoutViewport& viewport);

// Fills the edges `style` does not declare from `margins`, after `apply_style` ran.
void apply_parent_margins_style(YGNodeRef node, const style::ComputedStyle& style,
                                const ParentMargins& margins, const LayoutViewport& viewport);

// What a node's children inherit: a contents node forwards its own effective margins; a boxed
// node consumes the inheritance, so its children inherit nothing.
[[nodiscard]] ParentMargins child_margins_of(const style::ComputedStyle& style,
                                             const ParentMargins& effective,
                                             const LayoutViewport& viewport);

// A hash identifying one set of forwarded margins, for the retained tree's change test: it keeps
// eight bytes where the six edges would take forty-eight (the walk group is full), at the same
// collision odds the style digest already accepts. Consistent within a process only.
[[nodiscard]] std::uint64_t parent_margins_digest(const ParentMargins& margins) noexcept;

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

// SPDX-License-Identifier: MIT
//
// Derived style for the formatting-context layer: maps a `ComputedStyle` onto `ctx::ResolvedStyle`
// exactly as `layout_style.cpp` mapped it onto an old engine node, including the display/kind
// decision and the `display: contents` forwarding rules (ADR-136: flex factors and margins declared
// on a host travel to the first real box below it).

#pragma once

#include "calc_length.hpp"
#include "context/context_types.hpp"
#include "context/resolved_style.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <cstdint>

namespace tessera::ui::layout::ctx {

enum class DisplayKind : std::uint8_t {
    Flex,
    Block,
    Grid,
    GridLanes,
    Table,
    Hidden,
    Contents,
};

// The display value's context decision: `none` hidden, `contents` contents, grid/table containers,
// block-ish boxes (`block`, `table-cell`, `table-caption`, `list-item`) as block, everything else
// flex (the old adapter's default).
[[nodiscard]] DisplayKind resolve_display(const style::ComputedStyle& computed);

// The table part and keywords the table context reads (ADR-143 slice 6), packed for
// `LayoutNode::table_part`/`table_flags`. Computed by the retained sync, which invalidates a node
// when either changes.
struct ResolvedTableFlags {
    TablePart part = TablePart::None;
    std::uint8_t flags = 0;
    [[nodiscard]] bool operator==(const ResolvedTableFlags&) const noexcept = default;
};
[[nodiscard]] ResolvedTableFlags resolve_table_flags(const style::ComputedStyle& computed);

// The factors and margin edges a `display: contents` ancestor chain declared for the next real box
// (docs/design/layout-contexts.md; ADR-136 decision 7). Margin edges are in the old forwarded
// order: top, right, bottom, left, inline-start, inline-end.
struct ContentsForwarding {
    struct MarginEdge {
        enum class Kind : std::uint8_t { Undeclared, Points, Percent, Calc, Auto };
        float value = 0.0f;
        Kind kind = Kind::Undeclared;
        [[nodiscard]] bool declared() const noexcept {
            return kind != Kind::Undeclared;
        }
    };

    MarginEdge margin[6] = {};
    bool has_grow = false;
    float grow = 0.0f;
    bool has_shrink = false;
    float shrink = 0.0f;
    // Keeps the `Calc` margins valid (calc_length.hpp).
    CalcHold calc;

    [[nodiscard]] bool empty() const noexcept {
        return !has_grow && !has_shrink && !margin[0].declared() && !margin[1].declared() &&
               !margin[2].declared() && !margin[3].declared() && !margin[4].declared() &&
               !margin[5].declared();
    }
};

// A resolved style with what keeps its `Calc` lengths valid.
struct HeldStyle {
    ResolvedStyle style;
    CalcHold calc;
};

// What a contents node's children inherit: the chain's effective factors and margins, overridden
// edge by edge by what this contents node itself declares. A non-contents node consumes the
// inheritance (callers pass an empty value to its children).
[[nodiscard]] ContentsForwarding forward_contents(const style::ComputedStyle& computed,
                                                  const LayoutViewport& element_viewport,
                                                  const ContentsForwarding& inherited);

// Resolves one node's style against `element_viewport` (the base viewport with this element's
// `font-size` and nearest container units). `inherited` carries what a `display: contents` ancestor
// chain declared; it fills only edges/factors this node does not declare itself. `calc` receives
// what keeps the result's `Calc` lengths valid; without it a math function that mixes a percentage
// resolves as unset.
[[nodiscard]] ResolvedStyle
resolve_style(const style::ComputedStyle& computed, const LayoutViewport& element_viewport,
              const ContentsForwarding& inherited = ContentsForwarding{}, CalcHold* calc = nullptr);

} // namespace tessera::ui::layout::ctx

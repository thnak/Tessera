// SPDX-License-Identifier: MIT
//
// One node of the layout store (ADR-143 section 3.6): the context kind, the resolved layout style,
// the per-node cache, the unrounded layout and the tree links. The transient calculation fields at
// the end hold one pass's in-progress numbers (the flex context's measured dimensions and edge
// positions) without overwriting the last published `layout`; they are valid only while a context
// computation is in progress or during the same pass's box emission.

#pragma once

#include "context/context_types.hpp"
#include "context/node_layout_cache.hpp"
#include "context/resolved_style.hpp"
#include "tessera/ui/layout/layout_engine.hpp"
#include "tessera/ui/text/size_runs.hpp"
#include "tessera/ui/text/text_feature_runs.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace tessera::ui::style {
struct GridParsedStyle;
}

namespace tessera::ui::layout::ctx {

// The unrounded result of the last `PerformLayout`. `position` is relative to the parent's border
// box; the box walk computes its own indexes, so no box offsets are kept here.
struct NodeLayout {
    Point position;
    Size size;
    Size content_size;
    std::optional<float> first_baseline;
    // Padding plus border in points, the content insets of the published box.
    float inset_left = 0.0f;
    float inset_top = 0.0f;
    float inset_right = 0.0f;
    float inset_bottom = 0.0f;
};

struct LayoutNode {
    std::uint64_t id = 0;
    std::uint64_t style_digest = 0;
    // The caller's `LayoutInput::subtree_signature` mixed with the parent fill and the forwarded
    // `display: contents` values: equal means the host vouches that nothing under this node (in
    // any field layout reads) changed, so the sync skips the whole subtree (the retained tree's
    // signature skip). The style digest plus the tree shape and text are inside the signature.
    std::uint64_t subtree_digest = 0;
    LayoutNode* parent = nullptr;
    // Every child in layout order, in-flow and absolute alike; contexts reach the in-flow ones
    // through `LayoutTree::in_flow_children`.
    std::vector<LayoutNode*> children;
    ResolvedStyle style;
    NodeLayoutCache cache;
    NodeLayout layout;
    // How many absolute nodes sit below this one whose containing block is this node or an
    // ancestor: the sum, over children, of 1 for an absolute child, 0 for a relative child and the
    // child's own count for a static one. Zero means the dispatcher has nothing to resolve.
    std::uint32_t abs_below = 0;
    ContextKind kind = ContextKind::Leaf;
    // The parsed `grid-template-*`/placement values of this node (the style module's cached derived
    // record). The retained sync points it at the current `LayoutInput`'s style before layout, so
    // it is valid only for the duration of that engine call; a node whose context is not invoked
    // (cache hit) never reads it. Null for non-grid nodes and hand-built test nodes.
    const style::GridParsedStyle* grid = nullptr;
    // The node's own inputs changed (its cache was cleared, it has not been laid out since).
    bool dirty = true;
    // A descendant is dirty: this node's cached results are stale and are not used until a full
    // layout of the node clears the mark.
    bool child_dirty = false;
    // A hidden node whose subtree already holds the hidden (zero) layout.
    bool zeroed = false;
    // The height this node is given is content-derived (ContextInput::content_height). The parent
    // column sets it before calling the node; the node's own pass reads it. Here because these
    // bytes are padding, so the node does not grow.
    bool content_height = false;
    // Retained sync and the size-stable keep (ADR-143 slices 3 and 7): the last full layout's
    // input (kept even when the cache is cleared by a child-list edit), whether its own style or
    // kind changed since that layout, whether any call since the style change lacked exact sizes
    // on both axes (the old engine's `sawInexactCall`), and the sync pass that last saw this node.
    ContextInput last_layout_input;
    bool has_last_layout = false;
    bool style_changed = false;
    bool saw_inexact_call = false;
    // Set with the flex basis when that is the item's content height in a column: CSS's automatic
    // minimum size (Flexbox 1 section 4.5) then equals the basis, so the item cannot shrink. Here
    // and not beside the basis: this is padding, so the node does not grow.
    bool content_floored = false;
    std::uint32_t sync_pass = 0;

    // --- transient calculation state (one pass; see flex_context.cpp) -----------------------
    float calc_width = 0.0f; // the old engine's measuredDimension(Width)
    float calc_height = 0.0f;
    float computed_flex_basis = 0.0f;
    std::uint32_t line_index = 0;
    // Physical edge positions (left, top, right, bottom) of this node relative to its parent.
    float pos_left = 0.0f;
    float pos_top = 0.0f;
    float pos_right = 0.0f;
    float pos_bottom = 0.0f;
    // The layout pass's resolved margins/padding/border in points (physical order), and the
    // padding+border inset the published box carries.
    float resolved_margin[4] = {};
    float resolved_padding[4] = {};
    float resolved_border[4] = {};
    // Reused per-container item lists (flex lines and flattened contents children): steady frames
    // allocate nothing.
    std::vector<LayoutNode*> items;
    std::vector<LayoutNode*> line;

    // --- leaf payload (text nodes) -------------------------------------------------------------
    std::string text;
    text::TextStyle text_style;
    text::TextSizeRunsId text_runs{};
    text::TextFeatureRunsId text_feature_runs{};
    text::FontFeaturesId text_features{};
    std::uint32_t text_indent_q = 0;
    bool text_features_set = false;
    bool text_wrap = false;

    // --- table parts (ADR-143 slice 6) ----------------------------------------------------------
    // Packed at the end of the record, into space the alignment already left: the table context's
    // part and keyword flags, and a cell's authored spans. Every other node leaves them at their
    // defaults, so the node-size budget of ADR-143 section 5 item 6 is unchanged.
    std::uint16_t col_span = 1;
    std::uint16_t row_span = 1;
    TablePart table_part = TablePart::None;
    // The incremental box walk keeps no per-node box offset: it walks the emission order with a
    // running index and skips a clean subtree by its recorded box count, so the node record stays
    // at its ADR-143 section 5 item 6 budget.
    // The table keywords (low nibble, see `table_flags`) and the text-fit fact of the last box
    // walk (issue #490) in bits 4-5: 0 = not computed, 1 + `TextFit` = computed. The fact is
    // reused until the node is laid out again, so a steady frame does not re-measure every text
    // leaf (the walk's largest per-node cost). It packs into bits slice 6 left free, keeping the
    // node budget.
    std::uint8_t table_flags = 0;

    [[nodiscard]] bool text_fit_valid() const noexcept {
        return ((table_flags >> 4) & 0x3U) != 0;
    }
    [[nodiscard]] TextFit text_fit() const noexcept {
        const std::uint8_t state = (table_flags >> 4) & 0x3U;
        return state == 0 ? TextFit::Unknown : static_cast<TextFit>(state - 1);
    }
    void set_text_fit(TextFit fit) noexcept {
        table_flags = static_cast<std::uint8_t>((table_flags & 0xCFU) |
                                                ((static_cast<std::uint8_t>(fit) + 1U) << 4));
    }
    void invalidate_text_fit() noexcept {
        table_flags = static_cast<std::uint8_t>(table_flags & 0xCFU);
    }

    // The incremental box walk's "this node or a descendant needs its box checked" bit, packed in
    // `table_flags` bit 6 (bits 4-5 are the text-fit fact, the low nibble the table keywords; the
    // sync preserves 0xF0 and the box walk owns it, so no separate field is needed and the node
    // budget of ADR-143 section 5 item 6 is unchanged).
    [[nodiscard]] bool box_dirty() const noexcept {
        return (table_flags & 0x40U) != 0;
    }
    void set_box_dirty(bool value) noexcept {
        table_flags = static_cast<std::uint8_t>((table_flags & 0xBFU) | (value ? 0x40U : 0U));
    }

    // Whether a flex row's automatic minimum size froze this item in the last distribution
    // (flex_minimum.cpp), in `table_flags` bit 7, so the node does not grow.
    [[nodiscard]] bool flex_frozen() const noexcept {
        return (table_flags & 0x80U) != 0;
    }
    void set_flex_frozen(bool value) noexcept {
        table_flags = static_cast<std::uint8_t>((table_flags & 0x7FU) | (value ? 0x80U : 0U));
    }

    [[nodiscard]] bool is_out_of_flow() const noexcept {
        return style.position == Position::Absolute || style.position == Position::Fixed;
    }
    [[nodiscard]] bool is_positioned() const noexcept {
        return style.position != Position::Static;
    }
};

} // namespace tessera::ui::layout::ctx

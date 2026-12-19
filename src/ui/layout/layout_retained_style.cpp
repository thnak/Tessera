// SPDX-License-Identifier: MIT
//
// Re-applying the style of a retained node (layout_retained.cpp keeps the tree itself): the Yoga
// style, and every fact the frame path reads off it.

#include "layout_cold.hpp"
#include "layout_length.hpp"
#include "layout_measure.hpp"
#include "layout_retained.hpp"
#include "layout_style.hpp"
#include "tessera/ui/style/properties/layout_digest.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <bit>
#include <memory>

#include <yoga/Yoga.h>

namespace tessera::ui::layout::detail {

using detail::apply_parent_fill_style;
using detail::apply_parent_flex_style;
using detail::apply_parent_margins_style;
using detail::apply_style;
using detail::is_property_keyword;
using detail::order_value;
using detail::paint_padding_px;
using detail::parent_fill_of;
using detail::ParentFill;
using detail::with_element_font_size;

// The text-fit fact of `retained` is stale. Its box may still be what Yoga computes, so the box
// walk has to be told to look again: raising hasNewLayout marks the node, and its owners, as
// touched.
void invalidate_fit(RetainedNode& retained) {
    retained.aux->box.fit_valid = false;
    YGNodeSetHasNewLayout(retained.node, true);
}

// Mixes the container context into the style digest. Any deterministic mix is enough: the value is
// only ever compared with one this same function produced in this process. Zero is reserved for
// "never built" (`RetainedWalk::style_digest`), so the result is kept non-zero.
namespace {

std::uint64_t apply_container_units(std::uint64_t digest, const ContainerUnits& units) noexcept {
    constexpr std::uint64_t kMul = 0x9E3779B97F4A7C15ULL;
    std::uint64_t mixed = digest;
    mixed ^= (units.valid ? 1ULL : 0ULL) | (units.height_valid ? 2ULL : 0ULL);
    mixed = (mixed ^ std::bit_cast<std::uint32_t>(units.width)) * kMul;
    mixed = (mixed ^ std::bit_cast<std::uint32_t>(units.height)) * kMul;
    return mixed == 0 ? 1 : mixed;
}

} // namespace

std::uint64_t applied_style_digest(const LayoutInput& input) noexcept {
    return apply_container_units(style::layout_digest(input.style), input.container_units());
}

// Re-applies the style of a node whose layout digest changed, and refreshes every fact the frame
// path reads off it. Rebuilding from a pristine style rather than patching in place is what keeps
// the retained tree equal to the from-scratch one: `apply_style` only writes the longhands the
// style *has*, so a longhand the author just removed would otherwise keep its old Yoga value.
void apply_node_style(RetainedTreeState& state, RetainedNode& retained, const LayoutInput& input,
                      ParentFill parent_fill, ParentFlex parent_flex,
                      const ParentMargins& parent_margins) {
    // A sibling that shares the style's storage was already applied this pass: copy the result.
    const std::shared_ptr<const void> storage = input.style.identity();
    const AppliedStyleKey key{storage.get(), parent_fill, parent_flex, parent_margins,
                              input.container_units()};
    if (storage != nullptr) {
        if (const auto found = state.applied.find(key); found != state.applied.end()) {
            const AppliedStyle& template_style = found->second;
            YGNodeCopyStyle(retained.node, template_style.style_node.get());
            retained.aux->walk.style_digest = template_style.digest;
            retained.aux->walk.viewport_dependent = template_style.viewport_dependent;
            invalidate_fit(retained);
            retained.aux->walk.parent_fill = parent_fill;
            retained.aux->walk.grid = template_style.grid;
            retained.aux->walk.display_none = template_style.display_none;
            retained.aux->walk.child_fill = template_style.child_fill;
            retained.aux->walk.parent_flex = parent_flex;
            retained.aux->text.parent_margins_digest = parent_margins_digest(parent_margins);
            retained.aux->walk.rtl = template_style.rtl;
            retained.aux->walk.sizes_to_content = template_style.sizes_to_content;
            retained.aux->text.order = template_style.order;
            retained.aux->style.text_style = template_style.text_style;
            retained.aux->text.pad_left = template_style.pad_left;
            retained.aux->text.pad_top = template_style.pad_top;
            retained.aux->text.pad_right = template_style.pad_right;
            retained.aux->text.pad_bottom = template_style.pad_bottom;
            ++state.style_applications;
            ++state.style_template_hits;
            return;
        }
    }
    YGNodeCopyStyle(retained.node, state.pristine);
    const std::uint64_t viewport_reads = viewport_unit_reads();
    LayoutViewport element = with_element_font_size(state.viewport, input.style);
    element.container = input.container_units();
    apply_style(retained.node, input.style, element);
    apply_parent_fill_style(retained.node, input.style, parent_fill);
    apply_parent_flex_style(retained.node, input.style, parent_flex);
    // As in the cold builder, the forwarded margins land only off the grid-item path (the grid
    // engine owns a grid item's margins); the retained tree has no grid-item root, so this is
    // unconditional here.
    apply_parent_margins_style(retained.node, input.style, parent_margins, element);
    retained.aux->walk.style_digest = applied_style_digest(input);
    retained.aux->walk.viewport_dependent = viewport_unit_reads() != viewport_reads;
    invalidate_fit(retained); // text style, padding and `display` all feed the text-fit fact
    retained.aux->walk.parent_fill = parent_fill;
    retained.aux->walk.grid = is_grid_container(input.style);
    retained.aux->walk.display_none =
        is_property_keyword(input.style, style::PropertyId::Display, "none");
    retained.aux->walk.child_fill = parent_fill_of(retained.node, input.style);
    retained.aux->walk.parent_flex = parent_flex;
    retained.aux->text.parent_margins_digest = parent_margins_digest(parent_margins);
    retained.aux->walk.rtl = is_property_keyword(input.style, style::PropertyId::Direction, "rtl");
    retained.aux->walk.sizes_to_content =
        is_property_keyword(input.style, style::PropertyId::FieldSizing, "content");
    retained.aux->text.order = order_value(input.style);
    retained.aux->style.text_style = text::text_style_from(input.style);
    // The input builder already resolved the paragraph's features against the sheet's
    // `@font-feature-values` table; layout has no sheet pointer of its own (issue #1031).
    if (input.has_text_features()) {
        retained.aux->style.text_style.features = input.text_features();
    }
    retained.aux->style.text_style.feature_runs = input.text_feature_runs();
    retained.aux->text.pad_left = paint_padding_px(input.style, "padding-left");
    retained.aux->text.pad_top = paint_padding_px(input.style, "padding-top");
    retained.aux->text.pad_right = paint_padding_px(input.style, "padding-right");
    retained.aux->text.pad_bottom = paint_padding_px(input.style, "padding-bottom");
    ++state.style_applications;

    if (storage != nullptr && state.applied.size() < RetainedTreeState::kMaxAppliedStyles) {
        AppliedStyle& entry = state.applied[key];
        entry.style_node.reset(YGNodeNewWithConfig(unrounded_config()));
        YGNodeCopyStyle(entry.style_node.get(), retained.node);
        entry.digest = retained.aux->walk.style_digest;
        entry.viewport_dependent = retained.aux->walk.viewport_dependent;
        entry.grid = retained.aux->walk.grid;
        entry.display_none = retained.aux->walk.display_none;
        entry.child_fill = retained.aux->walk.child_fill;
        entry.rtl = retained.aux->walk.rtl;
        entry.sizes_to_content = retained.aux->walk.sizes_to_content;
        entry.order = retained.aux->text.order;
        entry.text_style = retained.aux->style.text_style;
        entry.pad_left = retained.aux->text.pad_left;
        entry.pad_top = retained.aux->text.pad_top;
        entry.pad_right = retained.aux->text.pad_right;
        entry.pad_bottom = retained.aux->text.pad_bottom;
    }
}

} // namespace tessera::ui::layout::detail

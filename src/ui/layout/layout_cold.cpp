// SPDX-License-Identifier: MIT
//
// The from-scratch layout path: build a Yoga tree for one `LayoutInput` tree, lay it out, collect
// the boxes, free it. `LayoutEngine::layout` uses the retained tree (layout_retained.cpp); this
// path stays for `layout_subtree`, for grid items, and as the oracle the differential test compares
// the retained tree against.

#include "layout_cold.hpp"
#include "layout_length.hpp"
#include "layout_measure.hpp"
#include "layout_style.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <yoga/Yoga.h>

namespace tessera::ui::layout::detail {
namespace {

using detail::apply_block_auto_margin_fill;
using detail::apply_parent_fill_style;
using detail::apply_parent_flex_style;
using detail::apply_parent_margins_style;
using detail::apply_root_min_height;
using detail::apply_style;
using detail::child_flex_of;
using detail::child_margins_of;
using detail::is_keyword;
using detail::is_property_keyword;
using detail::parent_fill_of;
using detail::ParentFill;
using detail::ParentFlex;
using detail::ParentMargins;
using detail::root_auto_margin_offset;
using detail::with_element_font_size;
using style::ComputedStyle;

struct MeasureContext {
    const LayoutInput* input = nullptr;
    text::TextStyle style;
    text::TextMeasureCache* cache = nullptr;
};

struct GridContext {
    const LayoutInput* input = nullptr;
    const LayoutViewport* viewport = nullptr;
    text::TextMeasureCache* cache = nullptr;
    YGNodeRef node = nullptr;
    // #1093: the wrapper content height a resolved percentage table height needs, or negative.
    float table_wrapper_height = -1.0f;
};

struct LayoutContext {
    const LayoutViewport* viewport = nullptr;
    text::TextMeasureCache* cache = nullptr;
};

YGSize measure_text(YGNodeConstRef node, float width, YGMeasureMode width_mode, float height,
                    YGMeasureMode height_mode) {
    auto* context = static_cast<MeasureContext*>(YGNodeGetContext(node));
    if (context == nullptr || context->cache == nullptr) {
        return YGSize{0.0f, 0.0f};
    }
    return measure_text_box(context->input->text(), context->style, *context->cache, width,
                            width_mode, height, height_mode);
}

YGSize measure_grid(YGNodeConstRef node, float width, YGMeasureMode width_mode, float height,
                    YGMeasureMode height_mode) {
    auto* context = static_cast<GridContext*>(YGNodeGetContext(node));
    if (context == nullptr) {
        return YGSize{0.0f, 0.0f};
    }
    const bool percent_height = is_table_container(context->input->style) &&
                                YGNodeStyleGetHeight(node).unit == YGUnitPercent;
    bool resolved_percent = false;
    const YGSize measured = measure_grid_box(
        *context->input, *context->viewport, *context->cache, width, width_mode, height,
        height_mode, table_containing_block_width(*context->input, node, *context->viewport),
        percent_height, &resolved_percent);
    if (resolved_percent) {
        context->table_wrapper_height = measured.height;
    }
    return measured;
}

YGNodeRef build_tree(const LayoutInput& input, const LayoutViewport& viewport,
                     text::TextMeasureCache& cache,
                     std::vector<std::unique_ptr<MeasureContext>>& measure_contexts,
                     std::vector<std::unique_ptr<GridContext>>& grid_contexts, bool as_grid_item,
                     ParentFill parent_fill = ParentFill::None, ParentFlex parent_flex = {},
                     ParentMargins parent_margins = {}) {
    YGNodeRef node = YGNodeNewWithConfig(unrounded_config());
    LayoutViewport element = with_element_font_size(viewport, input.style);
    // `cq*` lengths of this node resolve against its nearest ancestor container, which the host
    // resolved into the input from the last published layout; the base viewport carries none.
    element.container = input.container_units();
    apply_style(node, input.style, element);
    // Block: `margin: 0 auto` fill, no shrink (issue #611); flex column: stretch (issue #1028).
    apply_parent_fill_style(node, input.style, parent_fill);
    // A contents ancestor's declared flex factors land on this box (see ParentFlex).
    apply_parent_flex_style(node, input.style, parent_flex);
    // The same for its declared margins (see ParentMargins): the spacing a sheet aimed at the
    // host reaches the box Yoga lays out in its place. Skipped for a grid item, whose margins
    // the grid engine owns - it zeroes the root's below, and a contents chain inside a grid
    // subtree goes through that engine, not this path.
    if (!as_grid_item) {
        apply_parent_margins_style(node, input.style, parent_margins, element);
    }
    if (as_grid_item) {
        // The grid engine already positions the item's border box and folds the margins into the
        // track sizes, so a root that re-applied them would double-count.
        for (const YGEdge edge : {YGEdgeLeft, YGEdgeTop, YGEdgeRight, YGEdgeBottom}) {
            YGNodeStyleSetMargin(node, edge, 0.0f);
        }
    }
    if (is_grid_container(input.style)) {
        auto context = std::make_unique<GridContext>();
        context->input = &input;
        context->viewport = &viewport;
        context->cache = &cache;
        context->node = node;
        YGNodeSetContext(node, context.get());
        YGNodeSetMeasureFunc(node, measure_grid);
        grid_contexts.push_back(std::move(context));
        return node;
    }
    // `field-sizing: content` makes an editable field a measured leaf even when it is empty.
    const bool sizes_to_content =
        is_property_keyword(input.style, style::PropertyId::FieldSizing, "content");
    if ((!input.text().empty() || sizes_to_content) && input.children.empty()) {
        text::TextStyle measured = text::text_style_from(input.style);
        measured.size_runs = input.text_runs();
        measured.feature_runs = input.text_feature_runs();
        if (input.has_text_features()) {
            measured.features = input.text_features();
        }
        measured.first_line_indent = input.text_indent_px();
        measure_contexts.push_back(
            std::make_unique<MeasureContext>(MeasureContext{&input, measured, &cache}));
        YGNodeSetContext(node, measure_contexts.back().get());
        YGNodeSetMeasureFunc(node, measure_text);
    }
    std::vector<std::size_t> order;
    std::vector<int> keys;
    const bool permuted = child_layout_order(input, order, keys);
    const ParentFill child_fill = parent_fill_of(node, input.style);
    const ParentFlex child_flex = child_flex_of(input.style, parent_flex);
    // The margins a contents ancestor declared travel with the factors, resolved against this
    // node's own viewport context (its font size and container), as `apply_margin` resolves its
    // own - the host's `em` margins mean the host's font, the box's mean the box's.
    LayoutViewport element_here = with_element_font_size(viewport, input.style);
    element_here.container = input.container_units();
    const ParentMargins child_margins = child_margins_of(input.style, parent_margins, element_here);
    for (std::size_t i = 0; i < input.children.size(); ++i) {
        const std::size_t index = permuted ? order[i] : i;
        YGNodeInsertChild(node,
                          build_tree(input.children[index], viewport, cache, measure_contexts,
                                     grid_contexts, false, child_fill, child_flex, child_margins),
                          i);
    }
    return node;
}

YGDirection root_direction(const LayoutInput& root) {
    return is_property_keyword(root.style, style::PropertyId::Direction, "rtl") ? YGDirectionRTL
                                                                                : YGDirectionLTR;
}

void collect_grid_items(YGNodeRef node, const LayoutInput& input, float x, float y,
                        const LayoutContext& context, LayoutResult& result, std::size_t box_index) {
    const auto inset = [node](YGEdge edge) {
        return YGNodeLayoutGetPadding(node, edge) + YGNodeLayoutGetBorder(node, edge);
    };
    const float left = inset(YGEdgeLeft);
    const float top = inset(YGEdgeTop);
    if (is_property_keyword(input.style, style::PropertyId::Display, "none")) {
        for (const LayoutInput& child : input.children) {
            emit_zero_boxes(child, x + left, y + top, result);
        }
        return;
    }
    GridContentBox content;
    content.width = std::max(0.0f, YGNodeLayoutGetWidth(node) - left - inset(YGEdgeRight));
    content.height = std::max(0.0f, YGNodeLayoutGetHeight(node) - top - inset(YGEdgeBottom));
    content.width_definite = true;
    content.height_definite = true;
    content.containing_width = table_containing_block_width(input, node, *context.viewport);
    float out_width = 0.0f;
    float out_height = 0.0f;
    TableCaptions captions;
    run_grid(input, *context.viewport, content, *context.cache, x + left, y + top, &result.boxes,
             out_width, out_height, &captions);
    shrink_to_table_box(result.boxes[box_index], captions);
}

void collect_boxes(YGNodeRef node, const LayoutInput& input, float parent_x, float parent_y,
                   const LayoutContext& context, LayoutResult& result) {
    const float left = YGNodeLayoutGetLeft(node);
    const float top = YGNodeLayoutGetTop(node);
    const float x = parent_x + left;
    const float y = parent_y + top;
    const auto inset = [node](YGEdge edge) {
        return YGNodeLayoutGetPadding(node, edge) + YGNodeLayoutGetBorder(node, edge);
    };
    LayoutBox box{
        input.id, rhi::Rect{x, y, YGNodeLayoutGetWidth(node), YGNodeLayoutGetHeight(node)},
        LayoutInsets{inset(YGEdgeLeft), inset(YGEdgeTop), inset(YGEdgeRight), inset(YGEdgeBottom)}};
    box.text_fit = measure_text_fit(input, box.bounds, *context.cache);
    const std::size_t box_index = result.boxes.size();
    result.boxes.push_back(box);

    if (is_grid_container(input.style)) {
        collect_grid_items(node, input, x, y, context, result, box_index);
        return;
    }

    std::vector<std::size_t> order;
    std::vector<int> keys;
    const bool permuted = child_layout_order(input, order, keys);
    for (std::size_t i = 0; i < input.children.size(); ++i) {
        // Yoga's child index follows the resolved `order`, so the box walk must use the same
        // permutation to pair each Yoga node with its `LayoutInput`.
        const std::size_t index = permuted ? order[i] : i;
        collect_boxes(YGNodeGetChild(node, i), input.children[index], x, y, context, result);
    }
}

} // namespace

LayoutResult layout_cold(const LayoutInput& root, const LayoutViewport& viewport,
                         float available_width, float available_height,
                         text::TextMeasureCache& cache, bool as_grid_item, bool fill_root) {
    std::vector<std::unique_ptr<MeasureContext>> measure_contexts;
    std::vector<std::unique_ptr<GridContext>> grid_contexts;
    YGNodeRef root_node =
        build_tree(root, viewport, cache, measure_contexts, grid_contexts, as_grid_item);
    // A grid item that contains its inline size contributes zero when the tracks are sized
    // (available width unknown), but is stretched to its area when it is placed, like any grid item
    // with `width: auto`; the zero `apply_size_containment` wrote would pin it to nothing.
    if (as_grid_item && available_width >= 0.0f && contains_inline_size(root.style) &&
        has_auto_width(root.style)) {
        YGNodeStyleSetWidthAuto(root_node);
    }
    if (fill_root) {
        YGNodeStyleSetBoxSizing(root_node, YGBoxSizingBorderBox);
        if (available_width >= 0.0f) {
            YGNodeStyleSetWidth(root_node, available_width);
        }
        if (available_height >= 0.0f) {
            YGNodeStyleSetHeight(root_node, available_height);
        }
    }
    // The root is a page (#611): viewport-wide up to `max-width`, centred, at least viewport tall.
    const bool page = !as_grid_item && available_width >= 0.0f && available_height >= 0.0f;
    if (page) {
        apply_block_auto_margin_fill(root_node, true);
        apply_root_min_height(root_node, available_height);
    }
    const float yoga_width = available_width < 0.0f ? YGUndefined : available_width;
    const float yoga_height = page || available_height < 0.0f ? YGUndefined : available_height;
    const YGDirection direction = root_direction(root);
    YGNodeCalculateLayout(root_node, yoga_width, yoga_height, direction);
    bool percent_heights = false;
    for (const auto& context : grid_contexts) {
        if (context->table_wrapper_height >= 0.0f) {
            set_table_wrapper_height(context->node, context->table_wrapper_height);
            percent_heights = true;
        }
    }
    if (percent_heights) {
        YGNodeCalculateLayout(root_node, yoga_width, yoga_height, direction);
    }

    LayoutResult result;
    result.boxes.reserve(16);
    const LayoutContext context{&viewport, &cache};
    const float origin_x = page ? root_auto_margin_offset(root_node, available_width) : 0.0f;
    collect_boxes(root_node, root, origin_x, 0.0f, context, result);
    YGNodeFreeRecursive(root_node);
    return result;
}

} // namespace tessera::ui::layout::detail

// SPDX-License-Identifier: MIT
//
// The bridge from a public `LayoutInput` tree into `LayoutTree` and back to `LayoutResult`. It
// reproduces the root-page adjustments and box collection of the Yoga-backed engine (layout_cold /
// layout_retained) so the contexts can be checked against the committed parity snapshots.

#include "context/block_context.hpp"
#include "context/context_engine.hpp"
#include "context/context_engine_internal.hpp"
#include "context/flex_internal.hpp"
#include "context/grid_context.hpp"
#include "context/layout_tree.hpp"
#include "context/leaf_context.hpp"
#include "context/style_math.hpp"
#include "context/table_context.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <utility>
#include <vector>

namespace tessera::ui::layout::ctx {

namespace {

using style_math::is_defined;
using style_math::is_undefined;
using style_math::kUndefined;

ContextInput root_input_for(const ResolvedStyle& style, const LayoutViewport& viewport,
                            float owner_width, float owner_height) {
    ContextInput input;
    input.mode = RunMode::PerformLayout;
    if (is_defined(owner_width)) {
        input.parent_size.width = owner_width;
    }
    if (is_defined(owner_height)) {
        input.parent_size.height = owner_height;
    }
    const float margin_row = style_math::margin_for_axis(style, FlexDirection::Row, owner_width);

    // Width: the top-level `calculateLayout` rule.
    if (style_math::has_definite_length(style, style_math::Dimension::Width, owner_width)) {
        input.known.width = style_math::resolved_dimension(style, style_math::Dimension::Width,
                                                           owner_width, owner_width);
        input.avail.width = AvailableSpace::definite(std::max(0.0f, *input.known.width));
    } else {
        const float max_width = style_math::resolved_max_dimension(
            style, style_math::Dimension::Width, owner_width, owner_width);
        if (is_defined(max_width)) {
            input.avail.width = AvailableSpace::definite(max_width);
        } else if (is_defined(owner_width)) {
            input.known.width = owner_width - margin_row;
            input.avail.width = AvailableSpace::definite(std::max(0.0f, owner_width));
        } else {
            input.avail.width = AvailableSpace::max_content();
        }
    }
    // Height: the page passes the viewport height as undefined (`layout_cold` uses YGUndefined).
    const float height_reference = owner_height;
    if (style_math::has_definite_length(style, style_math::Dimension::Height, height_reference)) {
        input.known.height = style_math::resolved_dimension(style, style_math::Dimension::Height,
                                                            height_reference, owner_width);
        input.avail.height = AvailableSpace::definite(std::max(0.0f, *input.known.height));
    } else {
        const float max_height = style_math::resolved_max_dimension(
            style, style_math::Dimension::Height, height_reference, owner_width);
        if (is_defined(max_height)) {
            input.avail.height = AvailableSpace::definite(max_height);
        } else {
            input.avail.height = AvailableSpace::max_content();
        }
    }
    (void)viewport;
    return input;
}

float root_auto_margin_offset(const ResolvedStyle& style, float viewport_width, float root_width) {
    const bool auto_left = style.margin.left.is_auto();
    const bool auto_right = style.margin.right.is_auto();
    const float free = std::max(0.0f, viewport_width - root_width);
    if (auto_left) {
        return auto_right ? free / 2.0f : free;
    }
    return 0.0f;
}

float paint_padding_px(const style::ComputedStyle& style, const char* name) {
    const style::PropertyId id = style::property_id(name);
    if (id == style::PropertyId::Count) {
        return 0.0f;
    }
    const auto typed = style.effective_typed(id);
    if (!typed) {
        return 0.0f;
    }
    if (typed->tag == style::ValueTag::Length && typed->unit == style::Unit::Px) {
        return typed->as_float() >= 0.0f ? typed->as_float() : 0.0f;
    }
    if (typed->tag == style::ValueTag::Number) {
        return typed->as_float() >= 0.0f ? typed->as_float() : 0.0f;
    }
    return 0.0f;
}

TextFit measure_text_fit(const LayoutNode& node, const LayoutInput& input, const rhi::Rect& bounds,
                         text::TextMeasureCache& cache) {
    if (node.text.empty() || node.kind == ContextKind::Hidden) {
        return TextFit::Unknown;
    }
    const float pad_left = paint_padding_px(input.style, "padding-left");
    const float pad_top = paint_padding_px(input.style, "padding-top");
    const float pad_right = paint_padding_px(input.style, "padding-right");
    const float pad_bottom = paint_padding_px(input.style, "padding-bottom");
    const float content_width = std::max(0.0f, bounds.width - pad_left - pad_right);
    const float content_height = std::max(0.0f, bounds.height - pad_top - pad_bottom);
    if (content_width <= 0.0f || content_height <= 0.0f) {
        return TextFit::Unknown;
    }
    const text::TextStyle& text_style = node.text_style;
    text::TextConstraints constraints;
    constraints.max_width = content_width;
    constraints.wrap = node.text_wrap && text::white_space_wraps(text_style.white_space);
    const text::TextMetrics metrics = cache.measure(node.text, text_style, constraints);
    if (metrics.width > content_width || metrics.height > content_height) {
        return TextFit::Overflows;
    }
    if (text_style.line_height > 0.0f) {
        text::TextStyle natural = text_style;
        natural.line_height = 0.0f;
        const text::TextMetrics natural_metrics = cache.measure(node.text, natural, constraints);
        const float natural_line =
            natural_metrics.line_count > 0
                ? natural_metrics.height / static_cast<float>(natural_metrics.line_count)
                : 0.0f;
        constexpr float kLineHeightDeficit = 0.5f;
        if (text_style.line_height < natural_line - kLineHeightDeficit) {
            return TextFit::Unknown;
        }
    }
    return TextFit::Fits;
}

void collect_boxes(const LayoutNode& node, const LayoutInput& input, float parent_x, float parent_y,
                   text::TextMeasureCache& cache, LayoutResult& result) {
    const float x = parent_x + node.layout.position.x;
    const float y = parent_y + node.layout.position.y;
    LayoutBox box{input.id, rhi::Rect{x, y, node.layout.size.width, node.layout.size.height},
                  LayoutInsets{node.layout.inset_left, node.layout.inset_top,
                               node.layout.inset_right, node.layout.inset_bottom}};
    box.text_fit = measure_text_fit(node, input, box.bounds, cache);
    result.boxes.push_back(box);
    if (node.children.size() != input.children.size()) {
        return;
    }
    std::vector<std::size_t> order(node.children.size());
    for (std::size_t i = 0; i < order.size(); ++i) {
        order[i] = i;
    }
    for (std::size_t i = 1; i < order.size(); ++i) {
        const std::size_t key = order[i];
        const int key_order = node.children[key]->style.order;
        std::size_t j = i;
        while (j > 0 && node.children[order[j - 1]]->style.order > key_order) {
            order[j] = order[j - 1];
            --j;
        }
        order[j] = key;
    }
    for (const std::size_t index : order) {
        collect_boxes(*node.children[index], input.children[index], x, y, cache, result);
    }
}

} // namespace

ContextEngine::ContextEngine(text::TextMeasureCache& cache)
    : cache_(&cache) {
    reset_tree();
}

ContextEngine::~ContextEngine() = default;

void ContextEngine::reset_tree() {
    tree_ = std::make_unique<LayoutTree>();
    tree_->set_context(ContextKind::Block, &compute_block);
    tree_->set_context(ContextKind::Flex, &flex_detail::compute_flex);
    tree_->set_context(ContextKind::Grid, &compute_grid);
    tree_->set_context(ContextKind::Table, &compute_table);
    tree_->set_context(ContextKind::Leaf, &compute_leaf);
    tree_->set_keep_fn(ContextKind::Block, &can_keep_clean_children);
    tree_->set_keep_fn(ContextKind::Flex, &flex_detail::can_keep_clean_children);
    tree_->set_keep_fn(ContextKind::Grid, &can_keep_grid_children);
    tree_->set_text_cache(cache_);
}

ContextCounters& ContextEngine::counters() noexcept {
    return tree_->counters();
}

const ContextCounters& ContextEngine::counters() const noexcept {
    return tree_->counters();
}

LayoutResult ContextEngine::layout(const LayoutInput& root, const LayoutViewport& viewport) {
    reset_tree();
    pass_ = 0;
    LayoutResult result;
    sync_and_lay_out(result, root, viewport);
    return result;
}

void ContextEngine::layout_update(LayoutResult& result, const LayoutInput& root,
                                  const LayoutViewport& viewport) {
    sync_and_lay_out(result, root, viewport);
}

namespace {

const LayoutInput* find_input(const LayoutInput& root, std::uint64_t id) {
    if (root.id == id) {
        return &root;
    }
    for (const LayoutInput& child : root.children) {
        if (const LayoutInput* const found = find_input(child, id)) {
            return found;
        }
    }
    return nullptr;
}

} // namespace

LayoutResult ContextEngine::layout_subtree(const LayoutInput& root, std::uint64_t id,
                                           const LayoutViewport& viewport) {
    const LayoutInput* const sub = find_input(root, id);
    if (sub == nullptr) {
        return {};
    }
    ContextEngine isolated(*cache_);
    return isolated.layout(*sub, viewport);
}

void ContextEngine::sync_and_lay_out(LayoutResult& result, const LayoutInput& root_input,
                                     const LayoutViewport& viewport) {
    // Grid track lengths in viewport units resolve against this; unchanged between passes is a
    // no-op.
    tree_->set_viewport(Size{viewport.width, viewport.height});
    LayoutNode* root = nullptr;
    for (int attempt = 0; attempt < 2 && root == nullptr; ++attempt) {
        ++pass_;
        SyncScope scope{*tree_, root_input, viewport, pass_, false};
        root = sync_input(scope);
        if (scope.failed) {
            root = nullptr;
            reset_tree();
        }
    }
    result = LayoutResult{};
    if (root == nullptr) {
        return;
    }
    tree_->set_root(root);

    const bool page = viewport.width >= 0.0f && viewport.height >= 0.0f;
    const float owner_width = viewport.width < 0.0f ? kUndefined : viewport.width;
    const float owner_height = kUndefined; // page: layout_cold passes YGUndefined for height

    const ContextInput root_input_value =
        root_input_for(root->style, viewport, owner_width, owner_height);
    const ContextOutput out = compute_child_layout(*tree_, *root, root_input_value);
    root->calc_width = out.size.width;
    root->calc_height = out.size.height;
    flex_detail::set_initial_position(*root, root->style.direction, owner_width, owner_height);
    root->layout.position = Point{root->pos_left, root->pos_top};
    const float origin_x =
        page ? root_auto_margin_offset(root->style, viewport.width, root->layout.size.width) : 0.0f;

    result.boxes.reserve(16);
    collect_boxes(*root, root_input, origin_x, 0.0f, *cache_, result);
    result.changed_all = true;
}

LayoutResult layout_with_contexts(const LayoutInput& root, const LayoutViewport& viewport,
                                  text::TextMeasureCache& cache) {
    ContextEngine engine(cache);
    return engine.layout(root, viewport);
}

} // namespace tessera::ui::layout::ctx

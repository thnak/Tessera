// SPDX-License-Identifier: MIT
//
// The measure seam of the layout engine: Yoga's measure math, the grid item layouter, the CSS
// `order` permutation and the text-fit fact. Shared by the cold tree builder (layout_cold.cpp) and
// the retained tree (layout_retained.cpp), so both paths measure with the very same arithmetic.

#include "layout_cold.hpp"
#include "layout_length.hpp"
#include "layout_measure.hpp"
#include "layout_style.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <limits>
#include <numeric>
#include <string>
#include <string_view>

namespace tessera::ui::layout::detail {

using style::ComputedStyle;

YGConfigRef unrounded_config() {
    // Unrounded layout: Yoga's own pixel rounding floors a measured node's left edge and ceils its
    // right one, which moved a centred glyph by most of a pixel. Positions stay fractional and
    // paint snaps them (pixel_snap.cpp), so a centred mark is centred before it is snapped.
    static YGConfigRef config = [] {
        YGConfigRef created = YGConfigNew();
        YGConfigSetPointScaleFactor(created, 0.0f);
        return created;
    }();
    return config;
}

bool is_grid_container(const ComputedStyle& style) {
    // A table is laid out the same way: a measured leaf over a subtree an engine positions.
    return is_property_keyword(style, style::PropertyId::Display, "grid") ||
           is_property_keyword(style, style::PropertyId::Display, "inline-grid") ||
           is_table_container(style);
}

int order_value(const ComputedStyle& style) {
    float number = 0.0f;
    if (const auto typed = style.effective_typed(style::PropertyId::Order)) {
        if (typed->tag == style::ValueTag::Number) {
            number = typed->as_float();
        } else if (typed->tag == style::ValueTag::Integer) {
            number = static_cast<float>(static_cast<std::int32_t>(typed->payload));
        } else {
            return 0;
        }
    } else {
        const auto value = style.find(style::PropertyId::Order);
        if (value == nullptr) {
            return 0;
        }
        // `parse_number` trims and rejects a non-finite token.
        if (!parse_number(*value, number)) {
            return 0;
        }
    }
    // CSS `order` is an `<integer>`: a fractional or out-of-range value is invalid and falls back
    // to the initial `0` rather than silently truncating.
    if (number != std::floor(number) || number < -1.0e6f || number > 1.0e6f) {
        return 0;
    }
    return static_cast<int>(number);
}

bool child_layout_order(const LayoutInput& input, std::vector<std::size_t>& order,
                        std::vector<int>& keys) {
    order.clear();
    bool permuted = false;
    for (const LayoutInput& child : input.children) {
        if (order_value(child.style) != 0) {
            permuted = true;
            break;
        }
    }
    if (!permuted) {
        return false;
    }
    order.resize(input.children.size());
    std::iota(order.begin(), order.end(), std::size_t{0});
    // The key is read once per child, not once per comparison: a computed-style lookup is a map
    // search, and a stable sort compares O(n log n) times.
    keys.resize(input.children.size());
    for (std::size_t i = 0; i < input.children.size(); ++i) {
        keys[i] = order_value(input.children[i].style);
    }
    std::stable_sort(order.begin(), order.end(),
                     [&keys](std::size_t lhs, std::size_t rhs) { return keys[lhs] < keys[rhs]; });
    return true;
}

float paint_padding_px(const ComputedStyle& style, const char* property) {
    if (const style::PropertyId id = style::property_id(property); id != style::PropertyId::Count) {
        if (const auto typed = style.effective_typed(id)) {
            if (typed->tag == style::ValueTag::Length && typed->unit == style::Unit::Px) {
                return typed->as_float() >= 0.0f ? typed->as_float() : 0.0f;
            }
            if (typed->tag == style::ValueTag::Number) {
                return typed->as_float() >= 0.0f ? typed->as_float() : 0.0f;
            }
            return 0.0f;
        }
    }
    const auto value = style.find(property);
    if (value == nullptr) {
        return 0.0f;
    }
    std::string token = trim(*value);
    if (token.empty()) {
        return 0.0f;
    }
    if (token.size() > 2 && token.compare(token.size() - 2, 2, "px") == 0) {
        token = trim(std::string_view(token).substr(0, token.size() - 2));
    } else if (std::isalpha(static_cast<unsigned char>(token.back())) != 0 || token.back() == '%') {
        return 0.0f;
    }
    float number = 0.0f;
    if (!parse_number(token, number) || number < 0.0f) {
        return 0.0f;
    }
    return number;
}

TextFitInputs text_fit_inputs(const LayoutInput& input, const text::TextStyle& style) {
    TextFitInputs inputs;
    inputs.text = input.text();
    inputs.style = &style;
    inputs.text_wrap = input.text_wrap();
    inputs.display_none = is_property_keyword(input.style, style::PropertyId::Display, "none");
    inputs.pad_left = paint_padding_px(input.style, "padding-left");
    inputs.pad_top = paint_padding_px(input.style, "padding-top");
    inputs.pad_right = paint_padding_px(input.style, "padding-right");
    inputs.pad_bottom = paint_padding_px(input.style, "padding-bottom");
    return inputs;
}

TextFit measure_text_fit(const TextFitInputs& inputs, const rhi::Rect& bounds,
                         text::TextMeasureCache& cache) {
    if (inputs.text.empty() || inputs.display_none || inputs.style == nullptr) {
        return TextFit::Unknown;
    }
    const text::TextStyle& text_style = *inputs.style;
    const float content_width = std::max(0.0f, bounds.width - inputs.pad_left - inputs.pad_right);
    const float content_height = std::max(0.0f, bounds.height - inputs.pad_top - inputs.pad_bottom);
    // Paint returns before emitting anything when its content box is empty, so a degenerate box is
    // bounded - but it is not a fact worth proving, and `Unknown` keeps the safest answer.
    if (content_width <= 0.0f || content_height <= 0.0f) {
        return TextFit::Unknown;
    }

    text::TextConstraints constraints;
    constraints.max_width = content_width;
    constraints.wrap = inputs.text_wrap && text::white_space_wraps(text_style.white_space);
    const text::TextMetrics metrics = cache.measure(inputs.text, text_style, constraints);
    if (metrics.width > content_width || metrics.height > content_height) {
        return TextFit::Overflows;
    }

    // A `line-height` shorter than the font's own line box makes paint's half-leading place glyph
    // ink above and below the line box it reports, so the measured height would understate what
    // paint emits. `line-height: normal` (0 here) is the font's own box and keeps the ink inside
    // it, and an explicit value at least one pixel taller is safe too: the wrap rounds the ascent
    // and descent before deriving the baseline, which can move it by half a pixel either way, and
    // the one pixel covers that. A value shorter than the line box by at most kLineHeightDeficit
    // still keeps its ink within half that deficit plus the half-pixel rounding of the line box,
    // which is inside the one pixel of reach slack every painted box already carries
    // (`reaches_cull`, `paint_reach`). A design that sets `line-height: 14px` on 11 px text (a
    // 14.3 px line box) is the common case: without this every such label made its whole row, and
    // the scroll content above it, unbounded and so never culled. Anything tighter stays `Unknown`.
    if (text_style.line_height > 0.0f) {
        text::TextStyle natural = text_style;
        natural.line_height = 0.0f;
        const text::TextMetrics natural_metrics = cache.measure(inputs.text, natural, constraints);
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

TextFit measure_text_fit(const LayoutInput& input, const rhi::Rect& bounds,
                         text::TextMeasureCache& cache) {
    if (input.text().empty()) {
        return TextFit::Unknown;
    }
    text::TextStyle style = text::text_style_from(input.style);
    style.size_runs = input.text_runs();
    style.feature_runs = input.text_feature_runs();
    if (input.has_text_features()) {
        style.features = input.text_features();
    }
    style.first_line_indent = input.text_indent_px();
    return measure_text_fit(text_fit_inputs(input, style), bounds, cache);
}

void emit_zero_boxes(const LayoutInput& input, float x, float y, LayoutResult& result) {
    result.boxes.push_back(LayoutBox{input.id, rhi::Rect{x, y, 0.0f, 0.0f}, LayoutInsets{}});
    for (const LayoutInput& child : input.children) {
        emit_zero_boxes(child, x, y, result);
    }
}

YGSize measure_text_box(std::string_view text, const text::TextStyle& style,
                        text::TextMeasureCache& cache, float width, YGMeasureMode width_mode,
                        float height, YGMeasureMode height_mode) {
    text::TextConstraints constraints;
    constraints.max_width =
        width_mode == YGMeasureModeUndefined ? std::numeric_limits<float>::infinity() : width;
    constraints.wrap = width_mode != YGMeasureModeUndefined;
    // An empty `field-sizing: content` field is one line tall and no wider than its padding.
    const bool empty = text.empty();
    const text::TextMetrics metrics =
        cache.measure(empty ? std::string_view(" ") : text, style, constraints);

    const float measured_width =
        width_mode == YGMeasureModeExactly ? width : (empty ? 0.0f : metrics.width);
    const float measured_height = height_mode == YGMeasureModeExactly ? height : metrics.height;
    return YGSize{measured_width, measured_height};
}

float table_containing_block_width(const LayoutInput& container, YGNodeConstRef node,
                                   const LayoutViewport& viewport) {
    if (!is_table_container(container.style)) {
        return -1.0f;
    }
    constexpr const char* names[] = {"padding-left", "padding-top", "padding-right",
                                     "padding-bottom"};
    constexpr YGEdge edges[] = {YGEdgeLeft, YGEdgeTop, YGEdgeRight, YGEdgeBottom};
    for (std::size_t i = 0; i < 4; ++i) {
        const auto value = container.style.find(names[i]);
        if (value == nullptr) {
            continue;
        }
        const Length length = parse_length(*value, viewport);
        // A zero fraction says nothing about the containing block; Yoga has resolved every other
        // percentage side against exactly that width.
        if (length.kind == Length::Kind::Percent && length.value > 0.0f) {
            const float resolved = YGNodeLayoutGetPadding(node, edges[i]);
            if (resolved > 0.0f) {
                return resolved * 100.0f / length.value;
            }
        }
    }
    return -1.0f;
}

YGSize measure_grid_box(const LayoutInput& container, const LayoutViewport& viewport,
                        text::TextMeasureCache& cache, float width, YGMeasureMode width_mode,
                        float height, YGMeasureMode height_mode, float containing_width,
                        bool table_percent_height, bool* table_percent_resolved) {
    if (table_percent_resolved != nullptr) {
        *table_percent_resolved = false;
    }
    // Only an exact constraint makes the container size definite. `AtMost` is Yoga's fit-content
    // probe: the grid then sizes to its content and is clamped to the probe, so a `fr` track does
    // not claim space the container has not been given and `auto` tracks do not stretch.
    GridContentBox content;
    content.containing_width = containing_width;
    content.width_definite = width_mode == YGMeasureModeExactly;
    content.width = content.width_definite ? std::max(0.0f, width) : 0.0f;
    if (width_mode == YGMeasureModeAtMost) {
        content.max_width = std::max(0.0f, width);
    }
    content.height_definite = height_mode == YGMeasureModeExactly;
    content.height = content.height_definite ? std::max(0.0f, height) : 0.0f;
    // An authored table height is the table box's: the captions come on top of it.
    const float declared =
        height_mode == YGMeasureModeExactly
            ? -1.0f
            : table_declared_content_height(container.style, viewport, containing_width);
    if (declared >= 0.0f) {
        content.height_definite = true;
        content.height = declared;
        content.height_excludes_captions = true;
    } else if (table_percent_height && is_table_container(container.style) &&
               height_mode == YGMeasureModeExactly) {
        // Yoga resolved the authored percentage against the containing block's height; the
        // constraint is the table box's content height, and the wrapper adds the captions.
        content.height_definite = true;
        content.height = std::max(0.0f, height);
        content.height_excludes_captions = true;
        if (table_percent_resolved != nullptr) {
            *table_percent_resolved = true;
        }
    }
    float out_width = 0.0f;
    float out_height = 0.0f;
    run_grid(container, viewport, content, cache, 0.0f, 0.0f, nullptr, out_width, out_height);
    if (width_mode == YGMeasureModeAtMost) {
        out_width = std::min(out_width, std::max(0.0f, width));
    }
    if (height_mode == YGMeasureModeAtMost && declared < 0.0f) {
        out_height = std::min(out_height, std::max(0.0f, height));
    }
    return YGSize{out_width, out_height};
}

// The first text leaf in tree order that is not `display: none`, and its baseline measured from the
// item's border box top (boxes are in the item's own coordinates). Negative when there is none.
float first_baseline(const LayoutInput& input, const std::vector<LayoutBox>& boxes,
                     text::TextMeasureCache& cache) {
    if (is_property_keyword(input.style, style::PropertyId::Display, "none")) {
        return -1.0f;
    }
    if (!input.text().empty()) {
        for (const LayoutBox& box : boxes) {
            if (box.id != input.id) {
                continue;
            }
            text::TextStyle style = text::text_style_from(input.style);
            style.size_runs = input.text_runs();
            style.feature_runs = input.text_feature_runs();
            if (input.has_text_features()) {
                style.features = input.text_features();
            }
            style.first_line_indent = input.text_indent_px();
            text::TextConstraints constraints;
            constraints.max_width = std::max(0.0f, box.bounds.width - box.content_insets.left -
                                                       box.content_insets.right);
            constraints.wrap = input.text_wrap() && text::white_space_wraps(style.white_space);
            const text::TextMetrics metrics = cache.measure(input.text(), style, constraints);
            return box.bounds.y + box.content_insets.top + metrics.baseline;
        }
        return -1.0f;
    }
    for (const LayoutInput& child : input.children) {
        const float found = first_baseline(child, boxes, cache);
        if (found >= 0.0f) {
            return found;
        }
    }
    return -1.0f;
}

GridItemLayout layout_grid_item(void* raw, const LayoutInput& item, float available_width,
                                float available_height, bool fill, std::vector<LayoutBox>* boxes) {
    auto* context = static_cast<GridItemContext*>(raw);
    const LayoutResult result =
        layout_cold(item, *context->viewport, available_width, available_height, *context->cache,
                    /*as_grid_item=*/true, fill);
    if (boxes != nullptr) {
        boxes->insert(boxes->end(), result.boxes.begin(), result.boxes.end());
    }
    GridItemLayout layout;
    if (!result.boxes.empty()) {
        layout.width = result.boxes.front().bounds.width;
        layout.height = result.boxes.front().bounds.height;
        if (is_property_keyword(item.style, style::PropertyId::VerticalAlign, "baseline")) {
            layout.baseline = first_baseline(item, result.boxes, *context->cache);
        }
    }
    return layout;
}

void set_table_wrapper_height(YGNodeRef node, float wrapper_height) {
    const float inset =
        YGNodeLayoutGetPadding(node, YGEdgeTop) + YGNodeLayoutGetPadding(node, YGEdgeBottom) +
        YGNodeLayoutGetBorder(node, YGEdgeTop) + YGNodeLayoutGetBorder(node, YGEdgeBottom);
    const bool border_box = YGNodeStyleGetBoxSizing(node) == YGBoxSizingBorderBox;
    YGNodeStyleSetHeight(node, std::max(0.0f, wrapper_height) + (border_box ? inset : 0.0f));
}

void shrink_to_table_box(LayoutBox& box, const TableCaptions& captions) {
    box.bounds.y += captions.top;
    box.bounds.height = std::max(0.0f, box.bounds.height - captions.top - captions.bottom);
}

void run_grid(const LayoutInput& container, const LayoutViewport& viewport,
              const GridContentBox& content, text::TextMeasureCache& cache, float origin_x,
              float origin_y, std::vector<LayoutBox>* boxes, float& out_width, float& out_height,
              TableCaptions* captions) {
    GridItemContext item_context{&viewport, &cache};
    const GridItemLayouter layouter{&layout_grid_item, &item_context};
    const auto run = [&](auto& engine) {
        engine.run(content);
        out_width = engine.content_width();
        out_height = engine.content_height();
        if (boxes != nullptr) {
            engine.emit_boxes(origin_x, origin_y, *boxes);
        }
    };
    if (is_table_container(container.style)) {
        TableEngine table(container, viewport, layouter, content.containing_width);
        run(table);
        if (captions != nullptr) {
            captions->top = table.caption_top_height();
            captions->bottom = table.caption_bottom_height();
        }
        return;
    }
    GridEngine engine(container, viewport, layouter);
    run(engine);
}

} // namespace tessera::ui::layout::detail

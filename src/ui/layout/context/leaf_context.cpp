// SPDX-License-Identifier: MIT

#include "context/leaf_context.hpp"
#include "context/style_math.hpp"
#include "tessera/ui/text/text_measure.hpp"
#include "tessera/ui/text/text_measure_cache.hpp"

#include <limits>
#include <string_view>

namespace tessera::ui::layout::ctx {

namespace {

using namespace style_math;

enum class Mode : std::uint8_t { StretchFit, MaxContent, FitContent };

} // namespace

ContextOutput compute_leaf(LayoutTree& tree, LayoutNode& node, const ContextInput& input) {
    const float owner_width = input.parent_size.width.value_or(kUndefined);
    const float owner_height = input.parent_size.height.value_or(kUndefined);
    resolve_style_edges(node, owner_width);
    const float margin_row = margin_for_axis(node.style, FlexDirection::Row, owner_width);
    const float margin_column = margin_for_axis(node.style, FlexDirection::Column, owner_width);

    const float padding_border_row =
        padding_border_for_dimension(node.style, Dimension::Width, owner_width);
    const float padding_border_column =
        padding_border_for_dimension(node.style, Dimension::Height, owner_width);
    const float margin_axis_row = margin_row;
    const float margin_axis_column = margin_column;

    // the old engine's measure-func cache rule: a result measured under a looser or equal
    // constraint answers this call even though the dispatcher key differs (a leaf's output is
    // purely its measured size). The committed corpus pins the effect: measuring text again at
    // exactly the width a previous measurement returned can wrap one line further, a float boundary
    // the old engine's cache avoided. See docs/design/layout-contexts.md section 12.
    if (const ContextOutput* const cached =
            node.cache.lookup_compatible_measure(input, margin_row, margin_column);
        cached != nullptr) {
        node.calc_width = cached->size.width;
        node.calc_height = cached->size.height;
        return *cached;
    }

    float available_width = kUndefined;
    Mode width_mode = Mode::MaxContent;
    if (input.known.width.has_value()) {
        available_width = *input.known.width + margin_row;
        width_mode = Mode::StretchFit;
    } else if (input.avail.width.kind == AvailableSpace::Kind::Definite) {
        available_width = input.avail.width.value;
        width_mode = Mode::FitContent;
    }
    float available_height = kUndefined;
    Mode height_mode = Mode::MaxContent;
    if (input.known.height.has_value()) {
        available_height = *input.known.height + margin_column;
        height_mode = Mode::StretchFit;
    } else if (input.avail.height.kind == AvailableSpace::Kind::Definite) {
        available_height = input.avail.height.value;
        height_mode = Mode::FitContent;
    }

    float width = kUndefined;
    float height = kUndefined;
    if (width_mode == Mode::StretchFit && height_mode == Mode::StretchFit) {
        // Both dimensions are already determined: no text measurement.
        width = bound_axis(node.style, FlexDirection::Row, available_width - margin_axis_row,
                           owner_width, owner_width);
        height = bound_axis(node.style, FlexDirection::Column,
                            available_height - margin_axis_column, owner_height, owner_width);
    } else {
        const float outer_width = available_width - margin_axis_row;
        const float outer_height = available_height - margin_axis_column;
        float inner_width = outer_width;
        if (is_defined(inner_width)) {
            inner_width = max_or_defined(0.0f, inner_width - padding_border_row);
        }
        float inner_height = outer_height;
        if (is_defined(inner_height)) {
            inner_height = max_or_defined(0.0f, inner_height - padding_border_column);
        }
        text::TextConstraints constraints;
        constraints.max_width =
            width_mode == Mode::MaxContent ? std::numeric_limits<float>::infinity() : inner_width;
        constraints.wrap = width_mode != Mode::MaxContent;
        const std::string_view text =
            node.text.empty() ? std::string_view(" ") : std::string_view(node.text);
        text::TextMetrics metrics;
        if (text::TextMeasureCache* const cache = tree.text_cache(); cache != nullptr) {
            metrics = cache->measure(text, node.text_style, constraints);
        }
        const float measured_width = width_mode == Mode::StretchFit
                                         ? inner_width
                                         : (node.text.empty() ? 0.0f : metrics.width);
        const float measured_height =
            height_mode == Mode::StretchFit ? inner_height : metrics.height;
        const float result_width =
            (width_mode == Mode::MaxContent || width_mode == Mode::FitContent)
                ? measured_width + padding_border_row
                : outer_width;
        width = bound_axis(node.style, FlexDirection::Row, result_width, owner_width, owner_width);
        const float result_height =
            (height_mode == Mode::MaxContent || height_mode == Mode::FitContent)
                ? measured_height + padding_border_column
                : outer_height;
        height =
            bound_axis(node.style, FlexDirection::Column, result_height, owner_height, owner_width);
    }

    node.calc_width = width;
    node.calc_height = height;
    ContextOutput out;
    out.size = Size{width, height};
    out.content_size = out.size;
    out.first_baseline =
        height; // the old engine's leaf baseline without a custom baseline function
    return out;
}

} // namespace tessera::ui::layout::ctx

// SPDX-License-Identifier: MIT

#include "paint_list_marker.hpp"
#include "paint_properties.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/paint/list_marker_inside.hpp"
#include "tessera/ui/paint/paint_text_metrics.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/core/style_value.hpp"
#include "tessera/ui/style/text/list_style.hpp"
#include "tessera/ui/style/text/text_readers.hpp"
#include "tessera/ui/text/text_layout.hpp"
#include "tessera/ui/text/text_measure.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>

namespace tessera::ui::paint::detail {
namespace {

const std::string_view* aria_value(const Node& node, std::string_view name) {
    for (const Node::AriaAttribute& aria : node.aria_attributes()) {
        if (aria.name == name) {
            return &aria.value;
        }
    }
    return nullptr;
}

std::optional<std::int64_t> aria_integer(const Node& node, std::string_view name) {
    const std::string_view* text = aria_value(node, name);
    if (text == nullptr) {
        return std::nullopt;
    }
    std::int32_t value = 0;
    const char* begin = text->data();
    const char* end = begin + text->size();
    const auto [stop, error] = std::from_chars(begin, end, value);
    if (error != std::errc{} || stop != end) {
        return std::nullopt;
    }
    return value;
}

// HTML boolean attribute: present and not "false".
bool aria_flag(const Node& node, std::string_view name) {
    const std::string_view* text = aria_value(node, name);
    return text != nullptr && !style::keyword_equals(*text, "false");
}

} // namespace

ListNumber list_item_number(const Node& node, bool display_list_item) {
    ListNumber result;
    if (node.role_kind() != AriaRole::ListItem && !display_list_item) {
        return result;
    }
    result.item = true;
    const Node* parent = node.parent();
    if (parent == nullptr) {
        result.value = 1;
        return result;
    }
    std::int64_t count = 0;
    for (const auto& sibling : parent->live_children()) {
        count += sibling->role_kind() == AriaRole::ListItem ? 1 : 0;
    }
    const bool reversed = aria_flag(*parent, "aria-reversed");
    std::int64_t counter = aria_integer(*parent, "aria-start").value_or(reversed ? count : 1);
    for (const auto& sibling : parent->live_children()) {
        if (sibling->role_kind() != AriaRole::ListItem && sibling.get() != &node) {
            continue;
        }
        counter = aria_integer(*sibling, "aria-value").value_or(counter);
        if (sibling.get() == &node) {
            break;
        }
        counter += reversed ? -1 : 1;
    }
    result.value = static_cast<std::int32_t>(
        std::clamp<std::int64_t>(counter, std::numeric_limits<std::int32_t>::min(),
                                 std::numeric_limits<std::int32_t>::max()));
    return result;
}

bool is_list_item_display(const style::ComputedStyle& style) {
    const auto display = style.keyword_or_raw(style::PropertyId::Display);
    if (display == nullptr) {
        return false;
    }
    return tessera::detail::equals_lower(tessera::detail::trim(*display), "list-item");
}

std::string marker_image_asset(const style::ComputedStyle& style, const PaintContext& context) {
    const auto value = style.keyword_or_raw(style::PropertyId::ListStyleImage);
    if (value == nullptr) {
        return {};
    }
    std::optional<style::ListStyleImage> image = style::list_style_image_from_text(*value);
    if (!image || image->asset.empty()) {
        return {};
    }
    if (context.marker_image_available != nullptr &&
        !context.marker_image_available(context.marker_image_user, image->asset)) {
        return {};
    }
    return std::move(image->asset);
}

namespace {

// Emits one right-anchored marker text run on the item's first line.
void draw_marker_run(std::string_view marker, const text::TextStyle& text_style,
                     const PaintTextMetricsSource& source, const rhi::Color& color,
                     float anchor_right, float line_top, float baseline, float line_height,
                     PaintSink& sink, PaintStats& stats) {
    const float advance = source.advance(marker, text_style);
    TextDraw draw;
    draw.rect = {std::round(anchor_right - advance), std::round(line_top), advance, line_height};
    draw.text = marker;
    draw.font_size = text_style.font_size;
    draw.font_weight = text_style.font_weight;
    draw.italic = text_style.italic;
    draw.features = text_style.features;
    draw.color = color;
    draw.baseline = std::round(baseline);
    sink.draw_text(draw);
    ++stats.texts;
}

} // namespace

void paint_list_marker(const Node& node, const style::ComputedStyle& style, const rhi::Rect& rect,
                       float opacity, const PaintContext& context, PaintSink& sink,
                       PaintStats& stats) {
    const bool display_item = is_list_item_display(style);
    const ListNumber number = list_item_number(node, display_item);
    if (!number.item || opacity <= 0.0f) {
        return;
    }
    // A declared `::marker` rule styles the marker (issue #1005); when none matches, the item's own
    // style is the marker's style, which is the pre-#1005 behaviour byte for byte.
    const std::optional<style::ComputedStyle> marker_style =
        context.styles != nullptr ? context.styles->compute_pseudo_element(node, "marker", style)
                                  : std::nullopt;
    const style::ComputedStyle& marker = marker_style ? *marker_style : style;

    // An inside marker is the first-line box of the item's first Text, which draws it
    // (list_marker_inside.hpp); an item with no Text of its own keeps the outside marker. Inside
    // markers still paint from the item style (::marker support is outside markers only).
    const auto position = style.keyword_or_raw(style::PropertyId::ListStylePosition);
    if (position != nullptr && style::keyword_equals(*position, "inside") &&
        first_item_text(node) != nullptr) {
        return;
    }

    // `::marker { content: ... }` replaces the type's glyph or shape (issue #1005). The resolver
    // substitutes counters from the snapshot computed for this style generation. `content` is not
    // inherited, so a marker with no rule keeps the initial `normal` and avoids the resolver call.
    std::optional<std::string> content_override;
    if (const auto content = marker.keyword_or_raw(style::PropertyId::Content);
        content != nullptr && context.styles != nullptr &&
        !tessera::detail::equals_lower(tessera::detail::trim(*content), "normal")) {
        content_override = context.styles->marker_content(node, *content);
    }
    if (content_override && content_override->empty()) {
        return; // `content: none`
    }

    std::optional<style::ListStyleType> type;
    std::string image;
    if (!content_override) {
        const auto type_value = marker.keyword_or_raw(style::PropertyId::ListStyleType);
        if (type_value == nullptr) {
            return;
        }
        type = style::list_style_type_from_text(*type_value);
        image = marker_image_asset(marker, context);
        if (!type || (*type == style::ListStyleType::None && image.empty())) {
            return;
        }
    }

    rhi::Color color = current_color(marker);
    color.a *= opacity;
    if (color.a <= 0.0f) {
        return;
    }

    const style::FontFeatureValuesTable* feature_values =
        context.styles != nullptr ? context.styles->font_feature_values() : nullptr;
    const text::TextStyle text_style = text::text_style_from(marker, feature_values);
    StubPaintTextMetrics stub_source;
    const PaintTextMetricsSource* metrics_source =
        context.text_metrics_source != nullptr ? context.text_metrics_source : &stub_source;
    text::TextConstraints constraints;
    constraints.wrap = false;
    // Keyed through the pipeline cache (max_lines 0: the probe needs the true first line; the
    // "0" entry is shared by every item of the run).
    text::TextLayout local_first;
    const text::TextLayout* first_ptr = nullptr;
    if (context.text_layout_cache != nullptr && context.text_layout_cache->enabled()) {
        first_ptr =
            &context.text_layout_cache->get("0", text_style, constraints, *metrics_source, 0);
    } else {
        local_first = metrics_source->layout("0", text_style, constraints);
        first_ptr = &local_first;
    }
    const text::TextLayout& first = *first_ptr;
    if (first.lines.empty()) {
        return;
    }
    const text::TextLine& line = first.lines.front();

    const std::optional<rhi::Rect> padding_box = detail::padding_box(marker, rect);
    const float line_top = (padding_box ? padding_box->y : rect.y) +
                           length_value(marker, "padding-top").value_or(0.0f);
    const float baseline = line_top + line.baseline;
    if (content_override) {
        draw_marker_run(*content_override, text_style, *metrics_source, color, rect.x, line_top,
                        baseline, line.height, sink, stats);
        return;
    }
    draw_list_marker(*type, number.value, text_style, *metrics_source, color, rect.x, line_top,
                     baseline, line.height, sink, stats, image);
}

void paint_inside_marker(const InsideMarker& marker, std::string_view text,
                         const text::TextStyle& text_style, const PaintTextMetricsSource& source,
                         bool wrap, const rhi::Rect& content, PaintTextAlign align, float opacity,
                         PaintSink& sink, PaintStats& stats, TextLayoutCache* layout_cache) {
    rhi::Color color = current_color(marker.item_style);
    color.a *= opacity;
    if (color.a <= 0.0f) {
        return;
    }
    text::TextConstraints constraints;
    constraints.wrap = wrap;
    constraints.max_width = content.width;
    // The first line of the Text, laid out with the box it reserved: its width includes the box,
    // which is what the alignment shifts by, exactly as the glyph paths do. Keyed through the
    // pipeline cache (max_lines 0: only the first line is read, but the key must never carry a
    // clamped count another probe might trust).
    text::TextLayout local_layout;
    const text::TextLayout* layout_ptr = nullptr;
    if (layout_cache != nullptr && layout_cache->enabled()) {
        layout_ptr = &layout_cache->get(text, text_style, constraints, source, 0);
    } else {
        local_layout = source.layout(text, text_style, constraints);
        layout_ptr = &local_layout;
    }
    const text::TextLayout& layout = *layout_ptr;
    if (layout.lines.empty()) {
        return;
    }
    const text::TextLine& line = layout.lines.front();
    float line_x = content.x;
    if (align == PaintTextAlign::Center) {
        line_x += (content.width - line.width) * 0.5f;
    } else if (align == PaintTextAlign::End) {
        line_x += content.width - line.width;
    }
    line_x = std::max(content.x, line_x);
    draw_list_marker(marker.type, marker.ordinal, marker.text_style, source, color,
                     line_x + marker.width, content.y, content.y + line.baseline, line.height, sink,
                     stats, marker.image);
}

void draw_list_marker(style::ListStyleType type, std::int32_t ordinal,
                      const text::TextStyle& text_style, const PaintTextMetricsSource& source,
                      const rhi::Color& color, float anchor_right, float line_top, float baseline,
                      float line_height, PaintSink& sink, PaintStats& stats,
                      std::string_view image) {
    const float size = text_style.font_size;

    if (!image.empty()) {
        // The image replaces the type's glyph; its bottom edge sits on the baseline.
        const float edge = std::max(1.0f, std::round(size * kImageEm));
        ImageDraw draw;
        draw.rect = {std::round(anchor_right - size * kShapeGapEm - edge),
                     std::round(baseline - edge), edge, edge};
        draw.asset = image;
        draw.tint = {1.0f, 1.0f, 1.0f, color.a};
        sink.draw_image(draw);
        ++stats.images;
        return;
    }

    if (style::is_bullet_marker(type)) {
        const float shape = std::max(4.0f, std::round(size * kShapeEm));
        const float right = anchor_right - size * kShapeGapEm;
        const rhi::Rect box{std::round(right - shape),
                            std::round(baseline - size * kShapeRiseEm - shape * 0.5f), shape,
                            shape};
        switch (type) {
        case style::ListStyleType::Disc:
            sink.fill_rounded_rect(box, color, shape * 0.5f);
            break;
        case style::ListStyleType::Circle:
            sink.fill_rounded_ring(box, color, shape * 0.5f,
                                   std::max(1.0f, std::round(size / 16.0f)));
            break;
        case style::ListStyleType::Square:
            sink.fill_rect(box, color);
            break;
        case style::ListStyleType::None:
        case style::ListStyleType::Decimal:
        case style::ListStyleType::LowerAlpha:
        case style::ListStyleType::UpperAlpha:
        case style::ListStyleType::LowerRoman:
        case style::ListStyleType::UpperRoman:
            break;
        }
        ++stats.backgrounds;
        return;
    }

    const std::string marker = style::list_marker_text(type, ordinal);
    draw_marker_run(marker, text_style, source, color, anchor_right, line_top, baseline,
                    line_height, sink, stats);
}

} // namespace tessera::ui::paint::detail

// SPDX-License-Identifier: MIT

#include "tessera/ui/style/text/text_readers.hpp"

namespace tessera::ui::style {

std::optional<AggregateValue> aggregate_value_from_text(AggregateKind kind, std::string_view text) {
    return parse_aggregate_value(kind, text);
}

ColorParseResult color_from_text(std::string_view text) {
    return parse_color(text);
}

ClipPathValueResult clip_path_value_from_text(std::string_view text) {
    return parse_clip_path_value(text);
}

BlendMode blend_mode_from_text(std::string_view text) noexcept {
    return parse_blend_mode(text);
}

MediaQueryParseResult media_query_list_from_text(std::string_view text) {
    return parse_media_query_list(text);
}

std::optional<ListStyleType> list_style_type_from_text(std::string_view text) {
    return parse_list_style_type(text);
}

std::optional<ListStyleImage> list_style_image_from_text(std::string_view text) {
    return parse_list_style_image(text);
}

std::optional<float> outline_width_from_text(std::string_view text) {
    return parse_outline_width(text);
}

std::optional<float> outline_offset_from_text(std::string_view text) {
    return parse_outline_offset(text);
}

std::optional<float> stroke_width_from_text(std::string_view text) {
    return parse_stroke_width(text);
}

std::optional<SvgStrokeLineCap> stroke_linecap_from_text(std::string_view text) {
    return parse_stroke_linecap(text);
}

} // namespace tessera::ui::style

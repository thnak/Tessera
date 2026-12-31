// SPDX-License-Identifier: MIT

#include "color/math_function.hpp"
#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/path_data_parse.hpp"
#include "tessera/foundation/value/typed_print.hpp"
#include "tessera/foundation/value/value_codec.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/values/aggregate_parse.hpp"
#include "tessera/ui/style/values/backdrop_filter_parse.hpp"
#include "tessera/ui/style/values/background_layers_parse.hpp"
#include "tessera/ui/style/values/clip_path_parse.hpp"
#include "tessera/ui/style/values/filter_parse.hpp"
#include "tessera/ui/style/values/layer_geometry_parse.hpp"
#include "tessera/ui/style/values/mask_parse.hpp"
#include "tessera/ui/style/values/transform_parse.hpp"
#include "tessera/ui/style/values/typed_parse.hpp"

#include <cctype>
#include <utility>

namespace tessera::ui::style {

AggregateKind aggregate_kind_for(PropertyId property) noexcept {
    switch (property) {
    case PropertyId::BackgroundImage:
    case PropertyId::MaskImage:
        return AggregateKind::BackgroundLayers;
    case PropertyId::BackgroundSize:
        return AggregateKind::BackgroundSize;
    case PropertyId::BackgroundPosition:
        return AggregateKind::BackgroundPosition;
    case PropertyId::BackgroundRepeat:
        return AggregateKind::BackgroundRepeat;
    case PropertyId::BoxShadow:
        return AggregateKind::BoxShadows;
    case PropertyId::TextShadow:
        return AggregateKind::TextShadows;
    case PropertyId::Filter:
        return AggregateKind::Filter;
    case PropertyId::BackdropFilter:
    case PropertyId::WebkitBackdropFilter:
        return AggregateKind::BackdropFilter;
    case PropertyId::Transform:
        return AggregateKind::Transform;
    case PropertyId::TransformOrigin:
        return AggregateKind::TransformOrigin;
    case PropertyId::Translate:
        return AggregateKind::Translate;
    case PropertyId::Rotate:
        return AggregateKind::Rotate;
    case PropertyId::Scale:
        return AggregateKind::Scale;
    case PropertyId::BorderSpacing:
        return AggregateKind::BorderSpacing;
    case PropertyId::ScrollbarColor:
        return AggregateKind::ScrollbarColor;
    case PropertyId::ClipPath:
        return AggregateKind::ClipPath;
    case PropertyId::MaskSize:
        return AggregateKind::BackgroundSize;
    case PropertyId::MaskPosition:
        return AggregateKind::BackgroundPosition;
    case PropertyId::MaskRepeat:
        return AggregateKind::BackgroundRepeat;
    case PropertyId::MaskMode:
        return AggregateKind::MaskMode;
    case PropertyId::MaskOrigin:
        return AggregateKind::MaskOrigin;
    case PropertyId::MaskClip:
        return AggregateKind::MaskClip;
    case PropertyId::MaskComposite:
        return AggregateKind::MaskComposite;
    case PropertyId::ObjectPosition:
        return AggregateKind::ObjectPosition;
    case PropertyId::D:
        return AggregateKind::PathData;
    default:
        return AggregateKind::None;
    }
}

std::optional<AggregateValue> parse_aggregate_value(AggregateKind kind, std::string_view text,
                                                    bool count) {
    switch (kind) {
    case AggregateKind::BackgroundLayers: {
        if (const auto layers = parse_background_layers(text)) {
            return AggregateValue{*layers};
        }
        return std::nullopt;
    }
    case AggregateKind::BoxShadows: {
        if (const auto shadows = parse_box_shadow_list(text)) {
            return AggregateValue{*shadows};
        }
        return std::nullopt;
    }
    case AggregateKind::TextShadows: {
        if (const auto shadows = parse_text_shadow_list(text)) {
            return AggregateValue{*shadows};
        }
        return std::nullopt;
    }
    case AggregateKind::Filter: {
        const FilterParseResult parsed = parse_filter(text);
        if (!parsed.ok()) {
            return std::nullopt;
        }
        return AggregateValue{parsed.filter};
    }
    case AggregateKind::BackdropFilter: {
        const BackdropFilterParseResult parsed = parse_backdrop_filter(text);
        if (!parsed.ok()) {
            return std::nullopt;
        }
        return AggregateValue{parsed.filter};
    }
    case AggregateKind::Transform: {
        if (const auto value = parse_transform_value(text, count)) {
            return AggregateValue{*value};
        }
        return std::nullopt;
    }
    case AggregateKind::TransformOrigin: {
        if (const auto value = parse_transform_origin_value(text, count)) {
            return AggregateValue{*value};
        }
        return std::nullopt;
    }
    case AggregateKind::Translate: {
        if (const auto value = parse_translate_value(text, count)) {
            return AggregateValue{*value};
        }
        return std::nullopt;
    }
    case AggregateKind::Rotate: {
        if (const auto value = parse_rotate_value(text)) {
            return AggregateValue{*value};
        }
        return std::nullopt;
    }
    case AggregateKind::Scale: {
        if (const auto value = parse_scale_value(text)) {
            return AggregateValue{*value};
        }
        return std::nullopt;
    }
    case AggregateKind::BackgroundSize: {
        if (const auto list = parse_layer_size_list(text)) {
            return AggregateValue{*list};
        }
        return std::nullopt;
    }
    case AggregateKind::BackgroundPosition: {
        if (const auto list = parse_layer_position_list(text)) {
            return AggregateValue{*list};
        }
        return std::nullopt;
    }
    case AggregateKind::ObjectPosition: {
        if (const auto list = parse_layer_position_list(text); list && list->count == 1) {
            return AggregateValue{*list};
        }
        return std::nullopt;
    }
    case AggregateKind::BackgroundRepeat: {
        if (const auto list = parse_layer_repeat_list(text)) {
            return AggregateValue{*list};
        }
        return std::nullopt;
    }
    case AggregateKind::BorderSpacing: {
        // One `<length>` for both axes, or horizontal then vertical (whitespace separated).
        std::string_view rest = text;
        while (!rest.empty() && std::isspace(static_cast<unsigned char>(rest.front())) != 0) {
            rest.remove_prefix(1);
        }
        const auto next_token = [](std::string_view& value) -> std::string_view {
            while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front())) != 0) {
                value.remove_prefix(1);
            }
            std::size_t end = 0;
            while (end < value.size() &&
                   std::isspace(static_cast<unsigned char>(value[end])) == 0) {
                ++end;
            }
            const std::string_view token = value.substr(0, end);
            value.remove_prefix(end);
            return token;
        };
        const std::string_view first_text = next_token(rest);
        const std::string_view second_text = next_token(rest);
        if (first_text.empty() || !next_token(rest).empty()) {
            return std::nullopt;
        }
        const auto first = parse_length_component(first_text, count);
        if (!first) {
            return std::nullopt;
        }
        if (second_text.empty()) {
            return AggregateValue{BorderSpacingValue{*first, *first}};
        }
        const auto second = parse_length_component(second_text, count);
        if (!second) {
            return std::nullopt;
        }
        return AggregateValue{BorderSpacingValue{*first, *second}};
    }
    case AggregateKind::ScrollbarColor: {
        // Two colours (thumb then track), split at top-level whitespace so a colour function's
        // own spaces stay inside its token.
        const auto next_color_token = [](std::string_view& value) -> std::string_view {
            while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front())) != 0) {
                value.remove_prefix(1);
            }
            std::size_t end = 0;
            int depth = 0;
            while (end < value.size()) {
                const char character = value[end];
                if (character == '(') {
                    ++depth;
                } else if (character == ')' && depth > 0) {
                    --depth;
                } else if (depth == 0 && std::isspace(static_cast<unsigned char>(character)) != 0) {
                    break;
                }
                ++end;
            }
            const std::string_view token = value.substr(0, end);
            value.remove_prefix(end);
            return token;
        };
        std::string_view rest = text;
        const std::string_view thumb_text = next_color_token(rest);
        const std::string_view track_text = next_color_token(rest);
        if (thumb_text.empty() || track_text.empty() || !next_color_token(rest).empty()) {
            return std::nullopt;
        }
        const ColorParseResult thumb = parse_color(thumb_text);
        const ColorParseResult track = parse_color(track_text);
        if (!thumb.ok || !track.ok) {
            return std::nullopt;
        }
        return AggregateValue{ScrollbarColorValue{thumb.color, track.color}};
    }
    case AggregateKind::ClipPath: {
        const ClipPathValueResult parsed = parse_clip_path_value(text);
        if (parsed.invalid || parsed.unsupported || parsed.value.is_none()) {
            return std::nullopt;
        }
        return AggregateValue{parsed.value};
    }
    case AggregateKind::MaskMode: {
        if (const auto list = parse_mask_mode_list(text)) {
            return AggregateValue{*list};
        }
        return std::nullopt;
    }
    case AggregateKind::MaskOrigin: {
        if (const auto list = parse_mask_origin_list(text)) {
            return AggregateValue{*list};
        }
        return std::nullopt;
    }
    case AggregateKind::MaskClip: {
        if (const auto list = parse_mask_clip_list(text)) {
            return AggregateValue{*list};
        }
        return std::nullopt;
    }
    case AggregateKind::MaskComposite: {
        if (const auto list = parse_mask_composite_list(text)) {
            return AggregateValue{*list};
        }
        return std::nullopt;
    }
    case AggregateKind::PathData: {
        const PathDataParseResult parsed = path_data_from_text(text);
        if (!parsed.ok() || parsed.value.commands.empty()) {
            return std::nullopt;
        }
        return AggregateValue{parsed.value};
    }
    case AggregateKind::LengthMath: {
        if (auto program = detail::compile_length_math(text)) {
            return AggregateValue{std::move(*program)};
        }
        return std::nullopt;
    }
    case AggregateKind::None:
        return std::nullopt;
    }
    return std::nullopt;
}

std::optional<std::uint32_t> parse_and_intern(AggregateTable& table, AggregateKind kind,
                                              std::string_view text, bool count) {
    auto parsed = parse_aggregate_value(kind, text, count);
    if (!parsed) {
        return std::nullopt;
    }
    return table.intern(kind, text, std::move(*parsed));
}

namespace {

// A parser that is linked installs itself, so a program that links this object reads text values
// through `aggregate_value_from_text` without calling anything (`text_parsers.cpp` installs the
// same set for the programs that reach the parsers through another object).
[[maybe_unused]] const bool kAggregateTextParserInstalled = [] {
    install_aggregate_text_parser([](AggregateKind kind, std::string_view text) {
        return parse_aggregate_value(kind, text);
    });
    return true;
}();

} // namespace

} // namespace tessera::ui::style

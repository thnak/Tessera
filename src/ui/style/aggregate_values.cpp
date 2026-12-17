// SPDX-License-Identifier: MIT

#include "tessera/ui/style/aggregate_values.hpp"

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
    case AggregateKind::BackgroundRepeat: {
        if (const auto list = parse_layer_repeat_list(text)) {
            return AggregateValue{*list};
        }
        return std::nullopt;
    }
    case AggregateKind::None:
        return std::nullopt;
    }
    return std::nullopt;
}

} // namespace tessera::ui::style

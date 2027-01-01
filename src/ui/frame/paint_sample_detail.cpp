// SPDX-License-Identifier: MIT
//
// Helpers for the typed paint-only sample capture/blend path, split from interpolation.cpp
// (ADR-085 slice 7).

#include "paint_sample_detail.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/foundation/value/typed_tables.hpp"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>

namespace tessera::ui::frame::paint_sample_detail {
namespace {

template<typename T>
std::optional<T> declaration_aggregate(const style::Declaration& declaration,
                                       style::AggregateKind kind) {
    const style::ComputedValue& typed = declaration.typed;
    if (typed.tag == style::ValueTag::InlineRef) {
        const style::AggregateTable& aggregates = style::inline_typed_tables().aggregates;
        if (typed.payload < aggregates.size()) {
            const style::AggregateTable::Entry& entry = aggregates.at(typed.payload);
            if (entry.kind == kind) {
                if (const auto* value = std::get_if<T>(&entry.value)) {
                    return *value;
                }
            }
        }
        return std::nullopt;
    }
    if (typed.tag == style::ValueTag::InlineKeyword) {
        if (style::keyword_equals(style::symbols().name(style::Symbol{typed.payload}), "none")) {
            return T{};
        }
    }
    return std::nullopt;
}

} // namespace

bool paint_only_property(style::PropertyId id) noexcept {
    switch (id) {
    case style::PropertyId::BoxShadow:
    case style::PropertyId::TextShadow:
    case style::PropertyId::ClipPath:
    case style::PropertyId::BackgroundImage:
    case style::PropertyId::BackgroundSize:
    case style::PropertyId::BackgroundPosition:
    case style::PropertyId::BackgroundRepeat:
    case style::PropertyId::Filter:
    case style::PropertyId::BackdropFilter:
    case style::PropertyId::WebkitBackdropFilter:
    case style::PropertyId::MaskImage:
    case style::PropertyId::D:
        return true;
    default:
        return false;
    }
}

bool paint_field_present(const style::SampledPaintValues& values, style::PropertyId id) {
    switch (id) {
    case style::PropertyId::BoxShadow:
        return values.box_shadow.has_value();
    case style::PropertyId::TextShadow:
        return values.text_shadow.has_value();
    case style::PropertyId::ClipPath:
        return values.clip_path.has_value();
    case style::PropertyId::BackgroundImage:
        return values.background_image.has_value();
    case style::PropertyId::BackgroundSize:
        return values.background_size.has_value();
    case style::PropertyId::BackgroundPosition:
        return values.background_position.has_value();
    case style::PropertyId::BackgroundRepeat:
        return values.background_repeat.has_value();
    case style::PropertyId::Filter:
        return values.filter.has_value();
    case style::PropertyId::BackdropFilter:
    case style::PropertyId::WebkitBackdropFilter:
        return values.backdrop_filter.has_value();
    case style::PropertyId::MaskImage:
        return values.mask_image.has_value();
    case style::PropertyId::D:
        return values.path_data.has_value();
    default:
        return false;
    }
}

bool raw_field_present(const style::SampledRawPaintValues& values, style::PropertyId id) {
    switch (id) {
    case style::PropertyId::BoxShadow:
        return values.box_shadow.has_value();
    case style::PropertyId::TextShadow:
        return values.text_shadow.has_value();
    case style::PropertyId::ClipPath:
        return values.clip_path.has_value();
    case style::PropertyId::BackgroundImage:
        return values.background_image.has_value();
    case style::PropertyId::BackgroundSize:
        return values.background_size.has_value();
    case style::PropertyId::BackgroundPosition:
        return values.background_position.has_value();
    case style::PropertyId::BackgroundRepeat:
        return values.background_repeat.has_value();
    case style::PropertyId::Filter:
        return values.filter.has_value();
    case style::PropertyId::BackdropFilter:
    case style::PropertyId::WebkitBackdropFilter:
        return values.backdrop_filter.has_value();
    case style::PropertyId::MaskImage:
        return values.mask_image.has_value();
    case style::PropertyId::D:
        return values.path_data.has_value();
    default:
        return false;
    }
}

void extract_paint_value(const style::Declaration& declaration, style::PropertyId id,
                         style::SampledPaintValues& typed, style::SampledRawPaintValues& raw,
                         bool& have_typed, bool& have_raw) {
    const auto raw_fallback = [&]() {
        const std::string& value = declaration.value;
        switch (id) {
        case style::PropertyId::BoxShadow:
            raw.box_shadow = value;
            break;
        case style::PropertyId::TextShadow:
            raw.text_shadow = value;
            break;
        case style::PropertyId::ClipPath:
            raw.clip_path = value;
            break;
        case style::PropertyId::BackgroundImage:
            raw.background_image = value;
            break;
        case style::PropertyId::BackgroundSize:
            raw.background_size = value;
            break;
        case style::PropertyId::BackgroundPosition:
            raw.background_position = value;
            break;
        case style::PropertyId::BackgroundRepeat:
            raw.background_repeat = value;
            break;
        case style::PropertyId::Filter:
            raw.filter = value;
            break;
        case style::PropertyId::BackdropFilter:
        case style::PropertyId::WebkitBackdropFilter:
            raw.backdrop_filter = value;
            break;
        case style::PropertyId::MaskImage:
            raw.mask_image = value;
            break;
        case style::PropertyId::D:
            raw.path_data = value;
            break;
        default:
            break;
        }
        have_raw = true;
    };
    switch (id) {
    case style::PropertyId::BoxShadow:
        if (const auto value = declaration_aggregate<style::BoxShadowListValue>(
                declaration, style::AggregateKind::BoxShadows)) {
            typed.box_shadow = *value;
            have_typed = true;
        } else {
            raw_fallback();
        }
        return;
    case style::PropertyId::TextShadow:
        if (const auto value = declaration_aggregate<style::TextShadowListValue>(
                declaration, style::AggregateKind::TextShadows)) {
            typed.text_shadow = *value;
            have_typed = true;
        } else {
            raw_fallback();
        }
        return;
    case style::PropertyId::ClipPath:
        if (const auto value = declaration_aggregate<style::ClipPathValue>(
                declaration, style::AggregateKind::ClipPath)) {
            typed.clip_path = *value;
            have_typed = true;
        } else {
            raw_fallback();
        }
        return;
    case style::PropertyId::BackgroundImage:
        if (const auto value = declaration_aggregate<style::BackgroundLayerList>(
                declaration, style::AggregateKind::BackgroundLayers)) {
            typed.background_image = *value;
            have_typed = true;
        } else {
            raw_fallback();
        }
        return;
    case style::PropertyId::BackgroundSize:
        if (const auto value = declaration_aggregate<style::LayerSizeList>(
                declaration, style::AggregateKind::BackgroundSize)) {
            typed.background_size = *value;
            have_typed = true;
        } else {
            raw_fallback();
        }
        return;
    case style::PropertyId::BackgroundPosition:
        if (const auto value = declaration_aggregate<style::LayerPositionList>(
                declaration, style::AggregateKind::BackgroundPosition)) {
            typed.background_position = *value;
            have_typed = true;
        } else {
            raw_fallback();
        }
        return;
    case style::PropertyId::BackgroundRepeat:
        if (const auto value = declaration_aggregate<style::LayerRepeatList>(
                declaration, style::AggregateKind::BackgroundRepeat)) {
            typed.background_repeat = *value;
            have_typed = true;
        } else {
            raw_fallback();
        }
        return;
    case style::PropertyId::Filter:
        if (const auto value =
                declaration_aggregate<style::Filter>(declaration, style::AggregateKind::Filter)) {
            typed.filter = *value;
            have_typed = true;
        } else {
            raw_fallback();
        }
        return;
    case style::PropertyId::BackdropFilter:
    case style::PropertyId::WebkitBackdropFilter:
        if (const auto value = declaration_aggregate<style::BackdropFilter>(
                declaration, style::AggregateKind::BackdropFilter)) {
            typed.backdrop_filter = *value;
            have_typed = true;
        } else {
            raw_fallback();
        }
        return;
    case style::PropertyId::MaskImage:
        if (const auto value = declaration_aggregate<style::BackgroundLayerList>(
                declaration, style::AggregateKind::BackgroundLayers)) {
            typed.mask_image = *value;
            have_typed = true;
        } else {
            raw_fallback();
        }
        return;
    case style::PropertyId::D:
        if (const auto value = declaration_aggregate<style::PathDataValue>(
                declaration, style::AggregateKind::PathData)) {
            typed.path_data = *value;
            have_typed = true;
        } else {
            raw_fallback();
        }
        return;
    default:
        return;
    }
}

std::shared_ptr<const style::SampledPaintValues>
merge_paint_values(const std::shared_ptr<const style::SampledPaintValues>& base,
                   style::SampledPaintValues&& extra, bool have_extra) {
    if (!have_extra) {
        return base;
    }
    if (base == nullptr || base->empty()) {
        if (extra.empty()) {
            return nullptr;
        }
        return std::make_shared<const style::SampledPaintValues>(std::move(extra));
    }
    style::SampledPaintValues merged = *base;
    if (extra.box_shadow) {
        merged.box_shadow = std::move(extra.box_shadow);
    }
    if (extra.text_shadow) {
        merged.text_shadow = std::move(extra.text_shadow);
    }
    if (extra.clip_path) {
        merged.clip_path = std::move(extra.clip_path);
    }
    if (extra.background_image) {
        merged.background_image = std::move(extra.background_image);
    }
    if (extra.background_size) {
        merged.background_size = std::move(extra.background_size);
    }
    if (extra.background_position) {
        merged.background_position = std::move(extra.background_position);
    }
    if (extra.background_repeat) {
        merged.background_repeat = std::move(extra.background_repeat);
    }
    if (extra.filter) {
        merged.filter = std::move(extra.filter);
    }
    if (extra.backdrop_filter) {
        merged.backdrop_filter = std::move(extra.backdrop_filter);
    }
    if (extra.mask_image) {
        merged.mask_image = std::move(extra.mask_image);
    }
    if (extra.path_data) {
        merged.path_data = std::move(extra.path_data);
    }
    return std::make_shared<const style::SampledPaintValues>(std::move(merged));
}

std::shared_ptr<const style::SampledRawPaintValues>
merge_raw_values(const std::shared_ptr<const style::SampledRawPaintValues>& base,
                 style::SampledRawPaintValues&& extra, bool have_extra) {
    if (!have_extra) {
        return base;
    }
    if (base == nullptr || base->empty()) {
        if (extra.empty()) {
            return nullptr;
        }
        return std::make_shared<const style::SampledRawPaintValues>(std::move(extra));
    }
    style::SampledRawPaintValues merged = *base;
    if (extra.box_shadow) {
        merged.box_shadow = std::move(extra.box_shadow);
    }
    if (extra.text_shadow) {
        merged.text_shadow = std::move(extra.text_shadow);
    }
    if (extra.clip_path) {
        merged.clip_path = std::move(extra.clip_path);
    }
    if (extra.background_image) {
        merged.background_image = std::move(extra.background_image);
    }
    if (extra.background_size) {
        merged.background_size = std::move(extra.background_size);
    }
    if (extra.background_position) {
        merged.background_position = std::move(extra.background_position);
    }
    if (extra.background_repeat) {
        merged.background_repeat = std::move(extra.background_repeat);
    }
    if (extra.filter) {
        merged.filter = std::move(extra.filter);
    }
    if (extra.backdrop_filter) {
        merged.backdrop_filter = std::move(extra.backdrop_filter);
    }
    if (extra.mask_image) {
        merged.mask_image = std::move(extra.mask_image);
    }
    if (extra.path_data) {
        merged.path_data = std::move(extra.path_data);
    }
    return std::make_shared<const style::SampledRawPaintValues>(std::move(merged));
}

void merge_node_sample(PaintSample& into, PaintSample&& from) {
    const auto take = [](auto& field, auto& value) {
        if (value) {
            field = std::move(value);
        }
    };
    take(into.transform, from.transform);
    take(into.opacity, from.opacity);
    take(into.color, from.color);
    take(into.background_color, from.background_color);
    for (std::size_t index = 0; index < into.border_colors.size(); ++index) {
        take(into.border_colors[index], from.border_colors[index]);
    }
    if (from.paint != nullptr) {
        into.paint =
            into.paint == nullptr
                ? std::move(from.paint)
                : merge_paint_values(into.paint, style::SampledPaintValues(*from.paint), true);
    }
    if (from.raw_paint != nullptr) {
        into.raw_paint =
            into.raw_paint == nullptr
                ? std::move(from.raw_paint)
                : merge_raw_values(into.raw_paint, style::SampledRawPaintValues(*from.raw_paint),
                                   true);
    }
    if (from.svg != nullptr) {
        if (into.svg == nullptr) {
            into.svg = std::move(from.svg);
        } else {
            SvgPaintSample svg = *into.svg;
            SvgPaintSample added = *from.svg;
            take(svg.fill, added.fill);
            take(svg.stroke, added.stroke);
            take(svg.stroke_dashoffset, added.stroke_dashoffset);
            take(svg.stroke_dasharray, added.stroke_dasharray);
            into.svg = std::make_shared<const SvgPaintSample>(std::move(svg));
        }
    }
}

} // namespace tessera::ui::frame::paint_sample_detail

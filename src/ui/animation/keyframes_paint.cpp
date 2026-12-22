// SPDX-License-Identifier: MIT
//
// Typed paint-only keyframe helpers, split from keyframes.cpp (ADR-085 slice 7). See
// keyframes_paint.hpp.

#include "animation_paint_values.hpp"
#include "clip_path_interpolation.hpp"
#include "keyframes_paint.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/symbol.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/animation/path_data_interpolation.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace tessera::ui::animation::keyframes_paint {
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
        if (style::symbols().name(style::Symbol{typed.payload}) == "none") {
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

void store_raw_paint(PaintState& state, style::PropertyId id, std::string_view text) {
    const std::string value(text);
    switch (id) {
    case style::PropertyId::BoxShadow:
        state.raw.box_shadow = value;
        break;
    case style::PropertyId::TextShadow:
        state.raw.text_shadow = value;
        break;
    case style::PropertyId::ClipPath:
        state.raw.clip_path = value;
        break;
    case style::PropertyId::BackgroundImage:
        state.raw.background_image = value;
        break;
    case style::PropertyId::BackgroundSize:
        state.raw.background_size = value;
        break;
    case style::PropertyId::BackgroundPosition:
        state.raw.background_position = value;
        break;
    case style::PropertyId::BackgroundRepeat:
        state.raw.background_repeat = value;
        break;
    case style::PropertyId::Filter:
        state.raw.filter = value;
        break;
    case style::PropertyId::BackdropFilter:
    case style::PropertyId::WebkitBackdropFilter:
        state.raw.backdrop_filter = value;
        break;
    case style::PropertyId::MaskImage:
        state.raw.mask_image = value;
        break;
    case style::PropertyId::D:
        store_path_text(state, text);
        return;
    default:
        break;
    }
    state.has_raw = true;
}

void store_typed_paint(PaintState& state, style::PropertyId id, style::SampledPaintValues values,
                       bool present) {
    if (!present) {
        return;
    }
    switch (id) {
    case style::PropertyId::BoxShadow:
        state.values.box_shadow = std::move(values.box_shadow);
        break;
    case style::PropertyId::TextShadow:
        state.values.text_shadow = std::move(values.text_shadow);
        break;
    case style::PropertyId::ClipPath:
        state.values.clip_path = std::move(values.clip_path);
        break;
    case style::PropertyId::BackgroundImage:
        state.values.background_image = std::move(values.background_image);
        break;
    case style::PropertyId::BackgroundSize:
        state.values.background_size = std::move(values.background_size);
        break;
    case style::PropertyId::BackgroundPosition:
        state.values.background_position = std::move(values.background_position);
        break;
    case style::PropertyId::BackgroundRepeat:
        state.values.background_repeat = std::move(values.background_repeat);
        break;
    case style::PropertyId::Filter:
        state.values.filter = std::move(values.filter);
        break;
    case style::PropertyId::BackdropFilter:
    case style::PropertyId::WebkitBackdropFilter:
        state.values.backdrop_filter = std::move(values.backdrop_filter);
        break;
    case style::PropertyId::MaskImage:
        state.values.mask_image = std::move(values.mask_image);
        break;
    case style::PropertyId::D:
        state.values.path_data = std::move(values.path_data);
        break;
    default:
        break;
    }
    state.has_typed = true;
}

bool populate_endpoint_paint(PaintState& state, const style::Declaration& declaration) {
    const style::PropertyId id = style::property_id(declaration.property);
    if (!paint_only_property(id)) {
        return false;
    }
    style::SampledPaintValues values;
    switch (id) {
    case style::PropertyId::BoxShadow:
        if (const auto typed = declaration_aggregate<style::BoxShadowListValue>(
                declaration, style::AggregateKind::BoxShadows)) {
            values.box_shadow = *typed;
        } else {
            store_raw_paint(state, id, declaration.value);
            return true;
        }
        break;
    case style::PropertyId::TextShadow:
        if (const auto typed = declaration_aggregate<style::TextShadowListValue>(
                declaration, style::AggregateKind::TextShadows)) {
            values.text_shadow = *typed;
        } else {
            store_raw_paint(state, id, declaration.value);
            return true;
        }
        break;
    case style::PropertyId::ClipPath:
        if (const auto typed = declaration_aggregate<style::ClipPathValue>(
                declaration, style::AggregateKind::ClipPath)) {
            values.clip_path = *typed;
        } else {
            store_raw_paint(state, id, declaration.value);
            return true;
        }
        break;
    case style::PropertyId::BackgroundImage:
        if (const auto typed = declaration_aggregate<style::BackgroundLayerList>(
                declaration, style::AggregateKind::BackgroundLayers)) {
            values.background_image = *typed;
        } else {
            store_raw_paint(state, id, declaration.value);
            return true;
        }
        break;
    case style::PropertyId::BackgroundSize:
        if (const auto typed = declaration_aggregate<style::LayerSizeList>(
                declaration, style::AggregateKind::BackgroundSize)) {
            values.background_size = *typed;
        } else {
            store_raw_paint(state, id, declaration.value);
            return true;
        }
        break;
    case style::PropertyId::BackgroundPosition:
        if (const auto typed = declaration_aggregate<style::LayerPositionList>(
                declaration, style::AggregateKind::BackgroundPosition)) {
            values.background_position = *typed;
        } else {
            store_raw_paint(state, id, declaration.value);
            return true;
        }
        break;
    case style::PropertyId::BackgroundRepeat:
        if (const auto typed = declaration_aggregate<style::LayerRepeatList>(
                declaration, style::AggregateKind::BackgroundRepeat)) {
            values.background_repeat = *typed;
        } else {
            store_raw_paint(state, id, declaration.value);
            return true;
        }
        break;
    case style::PropertyId::Filter:
        if (const auto typed =
                declaration_aggregate<style::Filter>(declaration, style::AggregateKind::Filter)) {
            values.filter = *typed;
        } else {
            store_raw_paint(state, id, declaration.value);
            return true;
        }
        break;
    case style::PropertyId::BackdropFilter:
    case style::PropertyId::WebkitBackdropFilter:
        if (const auto typed = declaration_aggregate<style::BackdropFilter>(
                declaration, style::AggregateKind::BackdropFilter)) {
            values.backdrop_filter = *typed;
        } else {
            store_raw_paint(state, id, declaration.value);
            return true;
        }
        break;
    case style::PropertyId::MaskImage:
        if (const auto typed = declaration_aggregate<style::BackgroundLayerList>(
                declaration, style::AggregateKind::BackgroundLayers)) {
            values.mask_image = *typed;
        } else {
            store_raw_paint(state, id, declaration.value);
            return true;
        }
        break;
    case style::PropertyId::D:
        if (const auto typed = declaration_aggregate<style::PathDataValue>(
                declaration, style::AggregateKind::PathData)) {
            values.path_data = *typed;
        } else {
            // `none` is the keyword that clears the override; anything else is an untyped hole.
            if (tessera::detail::lower(tessera::detail::trim(declaration.value)) != "none") {
                store_raw_paint(state, id, declaration.value);
            }
            return true;
        }
        break;
    default:
        return false;
    }
    store_typed_paint(state, id, std::move(values), true);
    return true;
}

void publish_paint(PaintState&& state, std::shared_ptr<const style::SampledPaintValues>* out_paint,
                   std::shared_ptr<const style::SampledRawPaintValues>* out_raw) {
    if (out_paint != nullptr) {
        if (state.has_typed && !state.values.empty()) {
            *out_paint = std::make_shared<const style::SampledPaintValues>(std::move(state.values));
        } else {
            out_paint->reset();
        }
    }
    if (out_raw != nullptr) {
        if (state.has_raw && !state.raw.empty()) {
            *out_raw = std::make_shared<const style::SampledRawPaintValues>(std::move(state.raw));
        } else {
            out_raw->reset();
        }
    }
}

void populate_all_paint(PaintState& state, const std::vector<style::Declaration>& declarations) {
    for (const style::Declaration& declaration : declarations) {
        (void)populate_endpoint_paint(state, declaration);
    }
}

// The typed blend of one paint-only declaration pair. Returns false when either endpoint is an
// untyped hole (the caller keeps the textual fallback) or the property is not paint-only.
template<typename T>
void store_discrete_paint(PaintState& state, std::optional<T> style::SampledPaintValues::* member,
                          const T& chosen, const style::Declaration& from,
                          const style::Declaration& target, bool use_from,
                          style::Declaration& sampled) {
    state.values.*member = chosen;
    state.has_typed = true;
    sampled.value = use_from ? from.value : target.value;
    sampled.typed = use_from ? from.typed : target.typed;
}

bool blend_typed_paint(PaintState& state, style::PropertyId id, const style::Declaration& from,
                       const style::Declaration* target, double t, style::Declaration& sampled) {
    if (!paint_only_property(id) || target == nullptr) {
        return false;
    }
    const bool use_from = t < 0.5;
    switch (id) {
    case style::PropertyId::BoxShadow: {
        const auto lhs = declaration_aggregate<style::BoxShadowListValue>(
            from, style::AggregateKind::BoxShadows);
        const auto rhs = declaration_aggregate<style::BoxShadowListValue>(
            *target, style::AggregateKind::BoxShadows);
        if (!lhs || !rhs) {
            return false;
        }
        if (const auto mixed = interpolate_box_shadow_typed(*lhs, *rhs, t)) {
            state.values.box_shadow = *mixed;
            state.has_typed = true;
            format_box_shadow_typed_into(sampled.value, *mixed);
            return true;
        }
        store_discrete_paint(state, &style::SampledPaintValues::box_shadow, use_from ? *lhs : *rhs,
                             from, *target, use_from, sampled);
        return true;
    }
    case style::PropertyId::TextShadow: {
        const auto lhs = declaration_aggregate<style::TextShadowListValue>(
            from, style::AggregateKind::TextShadows);
        const auto rhs = declaration_aggregate<style::TextShadowListValue>(
            *target, style::AggregateKind::TextShadows);
        if (!lhs || !rhs) {
            return false;
        }
        if (const auto mixed = interpolate_text_shadow_typed(*lhs, *rhs, t)) {
            state.values.text_shadow = *mixed;
            state.has_typed = true;
            format_text_shadow_typed_into(sampled.value, *mixed);
            return true;
        }
        store_discrete_paint(state, &style::SampledPaintValues::text_shadow, use_from ? *lhs : *rhs,
                             from, *target, use_from, sampled);
        return true;
    }
    case style::PropertyId::ClipPath: {
        const auto lhs =
            declaration_aggregate<style::ClipPathValue>(from, style::AggregateKind::ClipPath);
        const auto rhs =
            declaration_aggregate<style::ClipPathValue>(*target, style::AggregateKind::ClipPath);
        if (!lhs || !rhs) {
            return false;
        }
        if (const auto mixed = interpolate_clip_path_typed(*lhs, *rhs, t)) {
            state.values.clip_path = *mixed;
            state.has_typed = true;
            format_clip_path_typed_into(sampled.value, *mixed);
            return true;
        }
        store_discrete_paint(state, &style::SampledPaintValues::clip_path, use_from ? *lhs : *rhs,
                             from, *target, use_from, sampled);
        return true;
    }
    case style::PropertyId::BackgroundImage: {
        const auto lhs = declaration_aggregate<style::BackgroundLayerList>(
            from, style::AggregateKind::BackgroundLayers);
        const auto rhs = declaration_aggregate<style::BackgroundLayerList>(
            *target, style::AggregateKind::BackgroundLayers);
        if (!lhs || !rhs) {
            return false;
        }
        if (const auto mixed = interpolate_background_image_typed(*lhs, *rhs, t)) {
            state.values.background_image = *mixed;
            state.has_typed = true;
            format_background_image_typed_into(sampled.value, *mixed);
            return true;
        }
        store_discrete_paint(state, &style::SampledPaintValues::background_image,
                             use_from ? *lhs : *rhs, from, *target, use_from, sampled);
        return true;
    }
    case style::PropertyId::BackgroundSize: {
        const auto lhs =
            declaration_aggregate<style::LayerSizeList>(from, style::AggregateKind::BackgroundSize);
        const auto rhs = declaration_aggregate<style::LayerSizeList>(
            *target, style::AggregateKind::BackgroundSize);
        if (!lhs || !rhs) {
            return false;
        }
        if (const auto mixed = interpolate_background_size_typed(*lhs, *rhs, t)) {
            state.values.background_size = *mixed;
            state.has_typed = true;
            format_background_size_typed_into(sampled.value, *mixed);
            return true;
        }
        store_discrete_paint(state, &style::SampledPaintValues::background_size,
                             use_from ? *lhs : *rhs, from, *target, use_from, sampled);
        return true;
    }
    case style::PropertyId::BackgroundPosition: {
        const auto lhs = declaration_aggregate<style::LayerPositionList>(
            from, style::AggregateKind::BackgroundPosition);
        const auto rhs = declaration_aggregate<style::LayerPositionList>(
            *target, style::AggregateKind::BackgroundPosition);
        if (!lhs || !rhs) {
            return false;
        }
        if (const auto mixed = interpolate_background_position_typed(*lhs, *rhs, t)) {
            state.values.background_position = *mixed;
            state.has_typed = true;
            format_background_position_typed_into(sampled.value, *mixed);
            return true;
        }
        store_discrete_paint(state, &style::SampledPaintValues::background_position,
                             use_from ? *lhs : *rhs, from, *target, use_from, sampled);
        return true;
    }
    case style::PropertyId::D: {
        const auto lhs =
            declaration_aggregate<style::PathDataValue>(from, style::AggregateKind::PathData);
        const auto rhs =
            declaration_aggregate<style::PathDataValue>(*target, style::AggregateKind::PathData);
        if (!lhs || !rhs) {
            return false; // a keyword or a hole: leave the untyped fallback
        }
        if (const auto mixed = interpolate_path_data_typed(*lhs, *rhs, t)) {
            state.values.path_data = *mixed;
            state.has_typed = true;
            format_path_data_typed_into(sampled.value, *mixed);
            return true;
        }
        // Different command lists are not a morph. CSS Masking 1 section 6.4 rejects the pair
        // rather than flipping at 50 %: hold `from` and count the diagnostic. A state entry was
        // never written, so `sampled` keeps the `from` endpoint it was seeded with.
        return true;
    }
    case style::PropertyId::BackgroundRepeat: {
        const auto lhs = declaration_aggregate<style::LayerRepeatList>(
            from, style::AggregateKind::BackgroundRepeat);
        const auto rhs = declaration_aggregate<style::LayerRepeatList>(
            *target, style::AggregateKind::BackgroundRepeat);
        if (!lhs || !rhs) {
            return false;
        }
        store_discrete_paint(state, &style::SampledPaintValues::background_repeat,
                             use_from ? *lhs : *rhs, from, *target, use_from, sampled);
        return true;
    }
    case style::PropertyId::Filter: {
        const auto lhs = declaration_aggregate<style::Filter>(from, style::AggregateKind::Filter);
        const auto rhs =
            declaration_aggregate<style::Filter>(*target, style::AggregateKind::Filter);
        if (!lhs || !rhs) {
            return false;
        }
        store_discrete_paint(state, &style::SampledPaintValues::filter, use_from ? *lhs : *rhs,
                             from, *target, use_from, sampled);
        return true;
    }
    case style::PropertyId::BackdropFilter:
    case style::PropertyId::WebkitBackdropFilter: {
        const auto lhs = declaration_aggregate<style::BackdropFilter>(
            from, style::AggregateKind::BackdropFilter);
        const auto rhs = declaration_aggregate<style::BackdropFilter>(
            *target, style::AggregateKind::BackdropFilter);
        if (!lhs || !rhs) {
            return false;
        }
        store_discrete_paint(state, &style::SampledPaintValues::backdrop_filter,
                             use_from ? *lhs : *rhs, from, *target, use_from, sampled);
        return true;
    }
    case style::PropertyId::MaskImage: {
        const auto lhs = declaration_aggregate<style::BackgroundLayerList>(
            from, style::AggregateKind::BackgroundLayers);
        const auto rhs = declaration_aggregate<style::BackgroundLayerList>(
            *target, style::AggregateKind::BackgroundLayers);
        if (!lhs || !rhs) {
            return false;
        }
        store_discrete_paint(state, &style::SampledPaintValues::mask_image, use_from ? *lhs : *rhs,
                             from, *target, use_from, sampled);
        return true;
    }
    default:
        return false;
    }
}

} // namespace tessera::ui::animation::keyframes_paint

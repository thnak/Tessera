// SPDX-License-Identifier: MIT
//
// The typed readers of `ComputedStyle` (`typed_color`, `typed_keyword`, `effective_typed`), split
// out of cascade_properties.cpp for the source-size budget. They resolve a registered property's
// typed delta, falling back to the registry's typed initial; inline typed values (ADR-085 slice 7b)
// index the process-wide inline tables (`ValueTag::Inline*`).

#include "tessera/foundation/value/symbol.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <algorithm>
#include <optional>
#include <string_view>

namespace tessera::ui::style {

namespace {
bool has_raw_delta_entry(const ComputedStyle& style, PropertyId property) {
    const ComputedStyle::Entries& entries = style.raw_delta();
    // Almost every style has no raw entry: answer before naming the property.
    if (entries.empty()) {
        return false;
    }
    const std::string_view name = property_name(property);
    const auto at =
        std::lower_bound(entries.begin(), entries.end(), name,
                         [](const auto& entry, std::string_view key) { return entry.first < key; });
    return at != entries.end() && at->first == name;
}

} // namespace

std::optional<ColorRgba> ComputedStyle::typed_color(PropertyId property) const noexcept {
    if (properties_ == nullptr) {
        return std::nullopt;
    }
    if (const auto at = std::lower_bound(
            properties_->typed.begin(), properties_->typed.end(), property,
            [](const ComputedValue& value, PropertyId key) { return value.id < key; });
        at != properties_->typed.end() && at->id == property) {
        if (at->tag == ValueTag::InlineColor) {
            const ColorTable& colors = inline_typed_tables().colors;
            if (at->payload >= colors.size()) {
                return std::nullopt;
            }
            return colors.at(at->payload);
        }
        if (at->tag != ValueTag::Color || properties_->typed_tables == nullptr) {
            return std::nullopt;
        }
        const ColorTable& colors = properties_->typed_tables->colors;
        if (at->payload >= colors.size()) {
            return std::nullopt;
        }
        return colors.at(at->payload);
    }
    if (has_raw_delta_entry(*this, property)) {
        return std::nullopt;
    }
    const auto* defaults = properties_->defaults.get();
    if (defaults == nullptr) {
        return std::nullopt;
    }
    const ComputedValue* initial = defaults->typed_initial_for(property);
    if (initial == nullptr || initial->tag != ValueTag::Color ||
        initial->payload >= defaults->typed_tables().colors.size()) {
        return std::nullopt;
    }
    return defaults->typed_tables().colors.at(initial->payload);
}

std::string_view ComputedStyle::typed_keyword(PropertyId property) const noexcept {
    if (properties_ == nullptr) {
        return {};
    }
    if (const auto at = std::lower_bound(
            properties_->typed.begin(), properties_->typed.end(), property,
            [](const ComputedValue& value, PropertyId key) { return value.id < key; });
        at != properties_->typed.end() && at->id == property) {
        if (at->tag == ValueTag::InlineKeyword) {
            return symbols().name(static_cast<Symbol>(at->payload));
        }
        if (at->tag != ValueTag::Keyword || properties_->typed_tables == nullptr) {
            return {};
        }
        return properties_->typed_tables->keywords.text(at->payload);
    }
    if (has_raw_delta_entry(*this, property)) {
        return {};
    }
    const auto* defaults = properties_->defaults.get();
    if (defaults == nullptr) {
        return {};
    }
    const ComputedValue* initial = defaults->typed_initial_for(property);
    if (initial == nullptr || initial->tag != ValueTag::Keyword ||
        initial->payload >= defaults->typed_tables().keywords.size()) {
        return {};
    }
    return defaults->typed_tables().keywords.text(initial->payload);
}

std::optional<ComputedValue> ComputedStyle::effective_typed(PropertyId property) const noexcept {
    if (properties_ == nullptr) {
        return std::nullopt;
    }
    if (const auto typed = find_typed(property)) {
        return typed;
    }
    if (has_raw_delta_entry(*this, property)) {
        return std::nullopt;
    }
    const auto* defaults = properties_->defaults.get();
    if (defaults == nullptr) {
        return std::nullopt;
    }
    if (const ComputedValue* initial = defaults->typed_initial_for(property)) {
        return *initial;
    }
    return std::nullopt;
}

} // namespace tessera::ui::style

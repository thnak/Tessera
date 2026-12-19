// SPDX-License-Identifier: MIT
//
// `ComputedStyle::aggregate`, split out of cascade_properties.cpp for the source-size budget.

#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/typed_tables.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

#include <algorithm>
#include <optional>
#include <string_view>

namespace tessera::ui::style {
namespace {

bool has_raw_entry(const ComputedStyle& style, PropertyId property) {
    const std::string_view name = property_name(property);
    const ComputedStyle::Entries& entries = style.raw_delta();
    const auto at =
        std::lower_bound(entries.begin(), entries.end(), name,
                         [](const auto& entry, std::string_view key) { return entry.first < key; });
    return at != entries.end() && at->first == name;
}

} // namespace

const AggregateValue* ComputedStyle::aggregate(PropertyId property) const noexcept {
    if (properties_ == nullptr || property == PropertyId::Count) {
        return nullptr;
    }
    if (const auto at = std::lower_bound(
            properties_->typed.begin(), properties_->typed.end(), property,
            [](const ComputedValue& value, PropertyId key) { return value.id < key; });
        at != properties_->typed.end() && at->id == property) {
        if (at->tag == ValueTag::InlineRef) {
            const AggregateTable& aggregates = inline_typed_tables().aggregates;
            return at->payload < aggregates.size() ? &aggregates.at(at->payload).value
                                                   : static_cast<const AggregateValue*>(nullptr);
        }
        if (at->tag != ValueTag::Ref || properties_->typed_tables == nullptr ||
            at->payload >= properties_->typed_tables->aggregates.size()) {
            return nullptr;
        }
        return &properties_->typed_tables->aggregates.at(at->payload).value;
    }
    if (has_raw_entry(*this, property)) {
        return nullptr;
    }
    const auto* defaults = properties_->defaults.get();
    if (defaults == nullptr) {
        return nullptr;
    }
    const ComputedValue* initial = defaults->typed_initial_for(property);
    if (initial == nullptr || initial->tag != ValueTag::Ref ||
        initial->payload >= defaults->typed_tables().aggregates.size()) {
        return nullptr;
    }
    return &defaults->typed_tables().aggregates.at(initial->payload).value;
}

std::optional<std::string_view> ComputedStyle::aggregate_text(PropertyId property) const noexcept {
    if (properties_ == nullptr || property == PropertyId::Count) {
        return std::nullopt;
    }
    if (has_raw_entry(*this, property)) {
        return std::nullopt;
    }
    if (const auto typed = find_typed(property)) {
        if (typed->tag == ValueTag::InlineRef) {
            const AggregateTable& aggregates = inline_typed_tables().aggregates;
            return typed->payload < aggregates.size()
                       ? std::optional<std::string_view>{aggregates.at(typed->payload).text}
                       : std::nullopt;
        }
        if (typed->tag != ValueTag::Ref || properties_->typed_tables == nullptr ||
            typed->payload >= properties_->typed_tables->aggregates.size()) {
            return std::nullopt;
        }
        return std::string_view{properties_->typed_tables->aggregates.at(typed->payload).text};
    }
    const auto* defaults = properties_->defaults.get();
    if (defaults == nullptr) {
        return std::nullopt;
    }
    const ComputedValue* initial = defaults->typed_initial_for(property);
    if (initial == nullptr || initial->tag != ValueTag::Ref ||
        initial->payload >= defaults->typed_tables().aggregates.size()) {
        return std::nullopt;
    }
    return std::string_view{defaults->typed_tables().aggregates.at(initial->payload).text};
}

} // namespace tessera::ui::style

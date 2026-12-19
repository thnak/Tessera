// SPDX-License-Identifier: MIT
//
// The text view of `ComputedStyle` (ADR-085 slice 7e): raw text entries are stored; a typed
// entry's readable CSS text is derived on demand from its typed value and table (`value_to_text`)
// for the Studio/devtools text path (and the legacy text reader), never stored beside it. Also the
// writers that keep the raw and typed deltas disjoint and drop a write equal to its default.

#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"
#include "tessera/ui/style/core/symbol.hpp"
#include "tessera/ui/style/values/typed_parse.hpp"
#include "tessera/ui/style/values/typed_tables.hpp"
#include "values/computed_value_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::style {
namespace {

ComputedStyle::Entries::const_iterator lower_bound_in(const ComputedStyle::Entries& values,
                                                      std::string_view normalized) {
    auto first = values.begin();
    auto count = values.end() - first;
    while (count > 0) {
        const auto half = count / 2;
        const auto middle = first + half;
        if (middle->first < normalized) {
            first = middle + 1;
            count -= half + 1;
        } else {
            count = half;
        }
    }
    return first;
}

ComputedStyle::Entries::iterator lower_bound_in_mutable(ComputedStyle::Entries& values,
                                                        std::string_view normalized) {
    return std::lower_bound(
        values.begin(), values.end(), normalized,
        [](const auto& entry, std::string_view key) { return entry.first < key; });
}

std::vector<ComputedValue>::iterator typed_lower(std::vector<ComputedValue>& values,
                                                 PropertyId id) {
    return std::lower_bound(
        values.begin(), values.end(), id,
        [](const ComputedValue& value, PropertyId key) { return value.id < key; });
}

bool typed_has(const std::vector<ComputedValue>& values, PropertyId id) {
    const auto at =
        std::lower_bound(values.begin(), values.end(), id,
                         [](const ComputedValue& value, PropertyId key) { return value.id < key; });
    return at != values.end() && at->id == id;
}

void typed_erase(std::vector<ComputedValue>& values, PropertyId id) {
    const auto at = typed_lower(values, id);
    if (at != values.end() && at->id == id) {
        values.erase(at);
    }
}

void typed_put(std::vector<ComputedValue>& values, ComputedValue value) {
    const auto at = typed_lower(values, value.id);
    if (at != values.end() && at->id == value.id) {
        *at = value;
    } else {
        values.insert(at, value);
    }
}

} // namespace

const std::vector<std::pair<std::string, std::string>>& ComputedStyle::raw_delta() const {
    return entries();
}

const ComputedStyle::Entries& ComputedStyle::text_delta() const {
    return derived<Entries>(DerivedSlot::TextDelta, [](const ComputedStyle& style) {
        Entries out;
        const Entries& raw = style.raw_delta();
        const std::span<const ComputedValue> typed = style.typed_delta();
        const std::shared_ptr<const TypedTables>& tables = style.typed_tables_ptr();
        out.reserve(raw.size() + typed.size());
        std::size_t ri = 0;
        std::size_t ti = 0;
        while (ri < raw.size() || ti < typed.size()) {
            const std::string_view raw_name = ri < raw.size() ? raw[ri].first : std::string_view{};
            const std::string_view typed_name =
                ti < typed.size() ? property_name(typed[ti].id) : std::string_view{};
            if (ti >= typed.size() || (ri < raw.size() && raw_name < typed_name)) {
                out.emplace_back(raw[ri].first, raw[ri].second);
                ++ri;
            } else if (ri >= raw.size() || typed_name < raw_name) {
                out.emplace_back(std::string(typed_name),
                                 derived_value_text(typed[ti], tables.get()));
                ++ti;
            } else {
                // The writers keep the two deltas disjoint; if a hand-built state collides, the
                // raw entry wins (it is what `find` checks first).
                out.emplace_back(raw[ri].first, raw[ri].second);
                ++ri;
                ++ti;
            }
        }
        return out;
    });
}

StyleValue ComputedStyle::keyword_or_raw(PropertyId property) const noexcept {
    if (properties_ == nullptr || property == PropertyId::Count) {
        return nullptr;
    }
    if (const auto typed = effective_typed(property)) {
        if (typed->tag == ValueTag::Keyword || typed->tag == ValueTag::InlineKeyword) {
            return StyleValue{typed_keyword(property)};
        }
        return nullptr;
    }
    const std::string_view name = property_name(property);
    const Entries& raw = entries();
    if (const auto at = lower_bound_in(raw, name); at != raw.end() && at->first == name) {
        return &at->second;
    }
    const StyleDefaults* defaults = properties_->defaults.get();
    return defaults != nullptr ? defaults->initial_of(static_cast<std::uint16_t>(property))
                               : StyleValue{};
}

std::string ComputedStyle::value_text(PropertyId property) const {
    if (properties_ == nullptr || property == PropertyId::Count) {
        return {};
    }
    const std::string_view name = property_name(property);
    const Entries& raw = entries();
    if (const auto at = lower_bound_in(raw, name); at != raw.end() && at->first == name) {
        return at->second;
    }
    if (const auto typed = find_typed(property)) {
        return derived_value_text(*typed, properties_->typed_tables.get());
    }
    const StyleDefaults* defaults = properties_->defaults.get();
    if (defaults == nullptr) {
        return {};
    }
    const StyleValue initial = defaults->initial_of(static_cast<std::uint16_t>(property));
    return initial != nullptr ? std::string(*initial) : std::string{};
}

StyleValue ComputedStyle::find(std::string_view property) const {
    // Property names are almost always already lower case; only materialise a copy when not.
    const bool lower = std::none_of(property.begin(), property.end(),
                                    [](unsigned char c) { return c >= 'A' && c <= 'Z'; });
    if (lower) {
        return find_normalized(property);
    }
    return find_normalized(normalize_property(property));
}

StyleValue ComputedStyle::find(PropertyId property) const {
    const std::string_view name = property_name(property);
    if (name.empty()) {
        return nullptr;
    }
    const Entries& raw = entries();
    if (const auto at = lower_bound_in(raw, name); at != raw.end() && at->first == name) {
        return &at->second;
    }
    if (find_typed(property)) {
        const Entries& text = text_delta();
        const auto at = lower_bound_in(text, name);
        return at != text.end() && at->first == name ? StyleValue{at->second} : StyleValue{};
    }
    const StyleDefaults* defaults = properties_ != nullptr ? properties_->defaults.get() : nullptr;
    return defaults != nullptr ? defaults->initial_of(static_cast<std::uint16_t>(property))
                               : StyleValue{};
}

StyleValue ComputedStyle::find_normalized(std::string_view normalized) const {
    if (is_custom_name(normalized)) {
        const Entries& block = custom_entries();
        const auto at = lower_bound_in(block, normalized);
        return at != block.end() && at->first == normalized ? &at->second : nullptr;
    }
    const Entries& raw = entries();
    if (const auto at = lower_bound_in(raw, normalized);
        at != raw.end() && at->first == normalized) {
        return &at->second;
    }
    const PropertyId id = property_id(normalized);
    if (id != PropertyId::Count && properties_ != nullptr && find_typed(id)) {
        const Entries& text = text_delta();
        const auto at = lower_bound_in(text, normalized);
        return at != text.end() && at->first == normalized ? StyleValue{at->second} : StyleValue{};
    }
    return properties_ != nullptr && properties_->defaults != nullptr
               ? properties_->defaults->find(normalized)
               : nullptr;
}

bool ComputedStyle::contains(std::string_view property) const {
    // The delta only: `initial`/`unset` leave a property to its default, and a caller asking
    // whether this style *holds* the entry must not see the default as one.
    return contains_normalized(normalize_property(property));
}

bool ComputedStyle::contains_normalized(std::string_view normalized) const {
    if (is_custom_name(normalized)) {
        const Entries& block = custom_entries();
        const auto at = lower_bound_in(block, normalized);
        return at != block.end() && at->first == normalized;
    }
    const Entries& raw = entries();
    const auto at = lower_bound_in(raw, normalized);
    if (at != raw.end() && at->first == normalized) {
        return true;
    }
    const PropertyId id = property_id(normalized);
    return id != PropertyId::Count && properties_ != nullptr && find_typed(id).has_value();
}

void ComputedStyle::set_normalized(std::string_view normalized, std::string value) {
    if (!is_custom_name(normalized)) {
        const PropertyId id = property_id(normalized);
        if (id != PropertyId::Count) {
            if (const auto parsed = parse_inline_typed_value(id, value)) {
                write_typed(id, *parsed);
                return;
            }
        }
    }
    write_raw(normalized, std::move(value));
}

void ComputedStyle::write_raw(std::string_view normalized, std::string value) {
    if (is_custom_name(normalized)) {
        // No registry default exists for a custom property, so nothing is redundant; but writing
        // the value it already has must not clone a block that is shared with the whole subtree.
        const Entries& block = custom_entries();
        const auto at = lower_bound_in(block, normalized);
        const bool held = at != block.end() && at->first == normalized;
        if (held && at->second == value) {
            return;
        }
        const auto index = at - block.cbegin();
        Entries& mutable_values = mutable_custom();
        if (held) {
            mutable_values[static_cast<std::size_t>(index)].second = std::move(value);
        } else {
            mutable_values.emplace(mutable_values.begin() + index, std::string(normalized),
                                   std::move(value));
        }
        return;
    }
    // The delta never stores a value equal to its default: the effective style is the same either
    // way, and this is what keeps a node's style a handful of entries (slice F).
    const StyleValue fallback = properties_ != nullptr && properties_->defaults != nullptr
                                    ? properties_->defaults->find(normalized)
                                    : StyleValue{};
    const bool redundant = fallback != nullptr && *fallback == value;
    const PropertyId id = property_id(normalized);
    const Entries& current = entries();
    const auto found = lower_bound_in(current, normalized);
    const bool exists = found != current.end() && found->first == normalized;
    const bool has_typed =
        id != PropertyId::Count && properties_ != nullptr && typed_has(properties_->typed, id);
    if (redundant) {
        if (exists || has_typed) {
            Entries& mutable_values = mutable_entries();
            if (exists) {
                const auto at = lower_bound_in(mutable_values, normalized);
                if (at != mutable_values.end() && at->first == normalized) {
                    mutable_values.erase(at);
                }
            }
            if (id != PropertyId::Count && properties_ != nullptr) {
                typed_erase(properties_->typed, id);
            }
        }
        return;
    }
    Entries& mutable_values = mutable_entries();
    const auto at = lower_bound_in_mutable(mutable_values, normalized);
    if (at != mutable_values.end() && at->first == normalized) {
        at->second = std::move(value);
    } else {
        mutable_values.emplace(at, std::string(normalized), std::move(value));
    }
    if (id != PropertyId::Count && properties_ != nullptr) {
        typed_erase(properties_->typed, id);
    }
}

void ComputedStyle::set_typed(PropertyId property, ComputedValue value) {
    if (property == PropertyId::Count || value.tag == ValueTag::None) {
        return;
    }
    value.id = property;
    write_typed(property, value);
}

void ComputedStyle::write_typed(PropertyId property, ComputedValue value) {
    if (property == PropertyId::Count || value.tag == ValueTag::None) {
        return;
    }
    value.id = property;
    const std::string_view name = property_name(property);
    bool redundant = false;
    if (properties_ != nullptr && properties_->defaults != nullptr) {
        if (const ComputedValue* initial = properties_->defaults->typed_initial_for(property)) {
            redundant = same_typed_semantics(value, properties_->typed_tables.get(), *initial,
                                             &properties_->defaults->typed_tables());
        }
    }
    const Entries& current = entries();
    const auto found = lower_bound_in(current, name);
    const bool exists = found != current.end() && found->first == name;
    const bool has_typed = properties_ != nullptr && typed_has(properties_->typed, property);
    if (redundant) {
        if (exists || has_typed) {
            Entries& mutable_values = mutable_entries();
            const auto at = lower_bound_in(mutable_values, name);
            if (at != mutable_values.end() && at->first == name) {
                mutable_values.erase(at);
            }
            if (properties_ != nullptr) {
                typed_erase(properties_->typed, property);
            }
        }
        return;
    }
    Entries& mutable_values = mutable_entries();
    const auto at = lower_bound_in(mutable_values, name);
    if (at != mutable_values.end() && at->first == name) {
        mutable_values.erase(at);
    }
    typed_put(properties_->typed, value);
}

void ComputedStyle::erase(std::string_view property) {
    const std::string normalized = normalize_property(property);
    if (is_custom_name(normalized)) {
        const Entries& block = custom_entries();
        const auto at = lower_bound_in(block, normalized);
        if (at != block.end() && at->first == normalized) {
            const auto index = at - block.cbegin();
            Entries& mutable_values = mutable_custom();
            mutable_values.erase(mutable_values.begin() + index);
        }
        return;
    }
    const Entries& current = entries();
    const auto found = lower_bound_in(current, normalized);
    const bool has_raw = found != current.end() && found->first == normalized;
    const PropertyId id = property_id(normalized);
    const bool has_typed =
        id != PropertyId::Count && properties_ != nullptr && typed_has(properties_->typed, id);
    if (!has_raw && !has_typed) {
        return;
    }
    Entries& mutable_values = mutable_entries();
    if (has_raw) {
        const auto at = lower_bound_in(mutable_values, normalized);
        if (at != mutable_values.end() && at->first == normalized) {
            mutable_values.erase(at);
        }
    }
    if (id != PropertyId::Count && properties_ != nullptr) {
        typed_erase(properties_->typed, id);
    }
}

void ComputedStyle::erase_all(std::vector<std::string> names) {
    if (names.empty()) {
        return;
    }
    for (std::string& name : names) {
        name = normalize_property(name);
    }
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    const auto matches = [&names](std::string_view name) {
        return std::binary_search(names.begin(), names.end(), name);
    };
    const bool raw_present = std::any_of(entries().begin(), entries().end(),
                                         [&](const auto& entry) { return matches(entry.first); });
    bool typed_present = false;
    if (properties_ != nullptr) {
        for (const ComputedValue& value : properties_->typed) {
            if (matches(property_name(value.id))) {
                typed_present = true;
                break;
            }
        }
    }
    if (raw_present || typed_present) {
        Entries& mutable_values = mutable_entries();
        std::erase_if(mutable_values, [&](const auto& entry) { return matches(entry.first); });
        for (const std::string& name : names) {
            if (const PropertyId id = property_id(name); id != PropertyId::Count) {
                typed_erase(properties_->typed, id);
            }
        }
    }
    const bool custom_present =
        std::any_of(custom_entries().begin(), custom_entries().end(),
                    [&](const auto& entry) { return matches(entry.first); });
    if (custom_present) {
        Entries& mutable_values = mutable_custom();
        std::erase_if(mutable_values, [&](const auto& entry) { return matches(entry.first); });
    }
}

void ComputedStyle::merge_missing(const Entries& defaults) {
    const Entries source = defaults;
    for (const auto& [name, value] : source) {
        if (!contains_normalized(name)) {
            set_normalized(name, value);
        }
    }
}

} // namespace tessera::ui::style

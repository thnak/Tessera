// SPDX-License-Identifier: MIT
//
// The effective-style view of a computed style (issue #735, slice F).
//
// A computed style stores only its delta over the registry's shared initial values, but every
// reader
// - layout, paint, the animation bridge, the codegen inspector - wants the *effective* style: the
// delta merged with those defaults, sorted by name. Materializing that would put the ~100-entry
// table back on every read, so `properties()` returns this view instead: a two-range merge that
// allocates nothing and yields views into the delta and the defaults table, both of which outlive
// it. The custom block (`--x`) is walked first: its names sort before every other name.

#include "tessera/ui/style/cascade.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui::style {

ComputedStyle::Properties::const_iterator& ComputedStyle::Properties::const_iterator::operator++() {
    advance();
    return *this;
}

void ComputedStyle::Properties::const_iterator::advance() {
    const std::size_t custom_size = custom_ != nullptr ? custom_->size() : 0;
    const std::size_t delta_size = custom_size + (delta_ != nullptr ? delta_->size() : 0);
    // One sequence: the custom block, then the ordinary delta (custom names sort first).
    const auto delta_at = [&](std::size_t index) -> const Entries::value_type& {
        return index < custom_size ? (*custom_)[index] : (*delta_)[index - custom_size];
    };
    const std::size_t default_size =
        defaults_ != nullptr ? static_cast<std::size_t>(defaults_->size()) : 0;
    while (di_ < delta_size || si_ < default_size) {
        const std::string_view delta_name =
            di_ < delta_size ? std::string_view(delta_at(di_).first) : std::string_view{};
        // A default with no initial value is absent until declared, so it is not part of the
        // effective style; skip it without materialising anything.
        while (si_ < default_size && !defaults_->initial_of(si_)) {
            ++si_;
        }
        const std::string_view default_name =
            si_ < default_size ? defaults_->name_of(si_) : std::string_view{};
        const StyleValue default_initial =
            si_ < default_size ? defaults_->initial_of(si_) : StyleValue{};
        if (di_ < delta_size && (si_ >= default_size || delta_name < default_name)) {
            current_ = Entry{delta_name, delta_at(di_).second};
            ++di_;
        } else if (si_ < default_size && (di_ >= delta_size || default_name < delta_name)) {
            current_ = Entry{default_name, *default_initial};
            ++si_;
        } else {
            // The delta wins on a name it holds; the default is the same property.
            current_ = Entry{delta_name, delta_at(di_).second};
            ++di_;
            ++si_;
        }
        done_ = false;
        return;
    }
    // Normalise the exhausted position, so every exhausted iterator compares equal to `end()`
    // whatever order it walked the two ranges in.
    di_ = delta_size;
    si_ = static_cast<std::uint16_t>(default_size);
    done_ = true;
}

std::size_t ComputedStyle::Properties::size() const {
    std::size_t count = 0;
    for (const_iterator it = begin(); it != end(); ++it) {
        ++count;
    }
    return count;
}

bool ComputedStyle::Properties::operator==(const Properties& other) const {
    const_iterator left = begin();
    const_iterator right = other.begin();
    const const_iterator left_end = end();
    const const_iterator right_end = other.end();
    while (left != left_end && right != right_end) {
        if (*left != *right) {
            return false;
        }
        ++left;
        ++right;
    }
    return left == left_end && right == right_end;
}

// --- The typed delta (ADR-085 slice 2) ---------------------------------------------------------
// The typed entries are sorted by PropertyId; the ordinary text delta stays alongside them as the
// raw/compatibility projection until the consumer slices finish migrating.

namespace {

// Local copy of the delta name search in computed_style.cpp: the custom-property paths here use it.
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

void ComputedStyle::set_typed(PropertyId property, ComputedValue value, std::string text) {
    if (property == PropertyId::Count) {
        return;
    }
    value.id = property;
    if (value.tag == ValueTag::None) {
        set_normalized(property_name(property), std::move(text));
        return;
    }
    set_entry(property_name(property), std::move(text), &value);
}

const std::vector<ComputedValue>& ComputedStyle::typed_entries() const {
    static const std::vector<ComputedValue> kEmpty;
    return properties_ != nullptr ? properties_->typed : kEmpty;
}

std::span<const ComputedValue> ComputedStyle::typed_delta() const noexcept {
    const std::vector<ComputedValue>& values = typed_entries();
    return std::span<const ComputedValue>(values.data(), values.size());
}

std::optional<ComputedValue> ComputedStyle::find_typed(PropertyId property) const {
    if (property == PropertyId::Count || properties_ == nullptr) {
        return std::nullopt;
    }
    const std::vector<ComputedValue>& values = properties_->typed;
    const auto at =
        std::lower_bound(values.begin(), values.end(), property,
                         [](const ComputedValue& value, PropertyId key) { return value.id < key; });
    if (at != values.end() && at->id == property) {
        return *at;
    }
    return std::nullopt;
}

bool ComputedStyle::same_typed_entries(const ComputedStyle& other) const noexcept {
    const std::vector<ComputedValue>& mine = typed_entries();
    const std::vector<ComputedValue>& theirs = other.typed_entries();
    if (mine != theirs) {
        return false;
    }
    // Typed indices mean nothing outside their tables; equal indices can name different colours.
    if (!mine.empty() && properties_ != nullptr && other.properties_ != nullptr) {
        return properties_->typed_tables == other.properties_->typed_tables;
    }
    return true;
}

void ComputedStyle::attach_typed_tables(std::shared_ptr<const TypedTables> tables) {
    if (tables == nullptr || properties_ == nullptr) {
        return;
    }
    properties_->typed_tables = std::move(tables);
}

const std::shared_ptr<const TypedTables>& ComputedStyle::typed_tables_ptr() const noexcept {
    static const std::shared_ptr<const TypedTables> kNone;
    return properties_ != nullptr ? properties_->typed_tables : kNone;
}
namespace {
bool has_raw_delta_entry(const ComputedStyle& style, PropertyId property) {
    const std::string_view name = property_name(property);
    const ComputedStyle::Entries& entries = style.delta();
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

void ComputedStyle::erase_all(std::vector<std::string> names) {
    if (names.empty()) {
        return;
    }
    for (std::string& name : names) {
        name = normalize_property(name);
    }
    std::sort(names.begin(), names.end());
    names.erase(std::unique(names.begin(), names.end()), names.end());
    // One delete pass over a sorted delta, instead of a binary search and a vector erase (a move of
    // every later entry) per property: the latter is quadratic for a theme with many invalid custom
    // properties. Gate each delta separately, so a batch that matches nothing leaves shared storage
    // untouched, exactly as single `erase` calls would.
    const auto matches = [&names](std::string_view name) {
        return std::binary_search(names.begin(), names.end(), name);
    };
    const auto any_present = [&matches](const Entries& values) {
        return std::any_of(values.begin(), values.end(),
                           [&](const auto& entry) { return matches(entry.first); });
    };
    if (any_present(entries())) {
        std::erase_if(mutable_entries(), [&](const auto& entry) { return matches(entry.first); });
        for (const std::string& name : names) {
            if (const PropertyId id = property_id(name); id != PropertyId::Count) {
                typed_erase(properties_->typed, id);
            }
        }
    }
    if (any_present(custom_entries())) {
        std::erase_if(mutable_custom(), [&](const auto& entry) { return matches(entry.first); });
    }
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
    const auto found = lower_bound(normalized);
    const PropertyId id = property_id(normalized);
    if (found != entries().end() && found->first == normalized) {
        const auto index = found - entries().cbegin();
        Entries& mutable_values = mutable_entries();
        mutable_values.erase(mutable_values.begin() + index);
        if (id != PropertyId::Count) {
            typed_erase(properties_->typed, id);
        }
    } else if (id != PropertyId::Count && properties_ != nullptr &&
               typed_has(properties_->typed, id)) {
        (void)mutable_entries();
        typed_erase(properties_->typed, id);
    }
}

void ComputedStyle::set_entry(std::string_view normalized, std::string value,
                              const ComputedValue* typed) {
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
    // way, and this is what keeps a node's style a handful of entries instead of ~100 (slice F).
    const StyleValue fallback = properties_ != nullptr && properties_->defaults != nullptr
                                    ? properties_->defaults->find(normalized)
                                    : StyleValue{};
    const bool redundant = fallback != nullptr && *fallback == value;
    const PropertyId id = property_id(normalized);
    const bool writes_typed = typed != nullptr && typed->tag != ValueTag::None;
    // Computed styles are mostly built in name order (inherited properties, then the initial
    // values), so appending is the common case.
    const Entries& current = entries();
    if (current.empty() || std::string_view(current.back().first) < normalized) {
        if (!redundant) {
            Entries& mutable_values = mutable_entries();
            mutable_values.emplace_back(std::string(normalized), std::move(value));
            if (id != PropertyId::Count) {
                if (writes_typed) {
                    typed_put(properties_->typed, *typed);
                } else {
                    typed_erase(properties_->typed, id);
                }
            }
        } else if (id != PropertyId::Count && properties_ != nullptr &&
                   typed_has(properties_->typed, id)) {
            (void)mutable_entries();
            typed_erase(properties_->typed, id);
        }
        return;
    }
    const auto found = lower_bound(normalized);
    const auto index = found - current.cbegin();
    const bool exists = found != current.end() && found->first == normalized;
    if (redundant) {
        const bool has_typed =
            id != PropertyId::Count && properties_ != nullptr && typed_has(properties_->typed, id);
        if (exists || has_typed) {
            Entries& mutable_values = mutable_entries();
            if (exists) {
                mutable_values.erase(mutable_values.begin() + index);
            }
            if (id != PropertyId::Count) {
                typed_erase(properties_->typed, id);
            }
        }
        return;
    }
    Entries& mutable_values = mutable_entries();
    if (exists) {
        mutable_values[static_cast<std::size_t>(index)].second = std::move(value);
    } else {
        mutable_values.emplace(mutable_values.begin() + index, std::string(normalized),
                               std::move(value));
    }
    if (id != PropertyId::Count) {
        if (writes_typed) {
            typed_put(properties_->typed, *typed);
        } else {
            typed_erase(properties_->typed, id);
        }
    }
}

void ComputedStyle::merge_missing(const Entries& defaults) {
    // Entries may be shared with another style: move strings out only when this style owns them.
    const bool owned = properties_ != nullptr && properties_.use_count() == 1;
    const Entries& mine_entries = entries();
    Entries merged;
    merged.reserve(mine_entries.size() + defaults.size());
    auto mine = mine_entries.begin();
    const auto take = [&](const Entries::value_type& entry) {
        if (owned) {
            merged.push_back(std::move(const_cast<Entries::value_type&>(entry)));
        } else {
            merged.push_back(entry);
        }
    };
    std::vector<const Entries::value_type*> custom_defaults;
    for (const auto& entry : defaults) {
        if (is_custom_name(entry.first)) {
            custom_defaults.push_back(&entry);
            continue;
        }
        while (mine != mine_entries.end() && mine->first < entry.first) {
            take(*mine++);
        }
        if (mine != mine_entries.end() && mine->first == entry.first) {
            take(*mine++);
        } else {
            merged.push_back(entry);
        }
    }
    for (; mine != mine_entries.end(); ++mine) {
        take(*mine);
    }
    std::shared_ptr<const StyleDefaults> defaults_table =
        properties_ != nullptr ? properties_->defaults : nullptr;
    std::shared_ptr<CustomBlock> custom = properties_ != nullptr ? properties_->custom : nullptr;
    std::vector<ComputedValue> typed;
    if (properties_ != nullptr) {
        typed = owned ? std::move(properties_->typed) : properties_->typed;
    }
    properties_ = std::make_shared<Storage>(std::move(merged));
    properties_->defaults = std::move(defaults_table);
    properties_->custom = std::move(custom);
    properties_->typed = std::move(typed);
    for (const Entries::value_type* entry : custom_defaults) {
        if (!contains_normalized(entry->first)) {
            set_normalized(entry->first, entry->second);
        }
    }
}

} // namespace tessera::ui::style

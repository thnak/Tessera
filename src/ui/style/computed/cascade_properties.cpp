// SPDX-License-Identifier: MIT
//
// The effective-style view of a computed style (issue #735, slice F), the typed delta's readers
// (ADR-085 slice 2). A computed style stores a raw text delta and a typed delta over the registry's
// shared initial values; `properties()` is the two-range merge of the derived text delta with the
// defaults, sorted by name, allocating nothing beyond the derived text cache `delta()` builds once
// per style (slice 7e). The custom block (`--x`) is walked first: its names sort before every
// other name.

#include "tessera/ui/style/computed/computed_style.hpp"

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
    if (tables == nullptr) {
        return;
    }
    if (properties_ == nullptr) {
        properties_ = std::make_shared<Storage>();
    }
    if (properties_->typed_tables == tables) {
        return;
    }
    properties_->typed_tables = std::move(tables);
    // Derived values (the text view of typed entries, the layout digest) were built against the
    // old tables and are stale.
    invalidate_derived();
}

const std::shared_ptr<const TypedTables>& ComputedStyle::typed_tables_ptr() const noexcept {
    static const std::shared_ptr<const TypedTables> kNone;
    return properties_ != nullptr ? properties_->typed_tables : kNone;
}

} // namespace tessera::ui::style

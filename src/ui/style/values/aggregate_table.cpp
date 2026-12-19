// SPDX-License-Identifier: MIT

#include "tessera/ui/style/values/typed_tables.hpp"

#include <string>
#include <utility>

namespace tessera::ui::style {
namespace {

std::string table_key(AggregateKind kind, std::string_view text) {
    std::string key;
    key.reserve(text.size() + 1);
    key.push_back(static_cast<char>(kind));
    key.append(text);
    return key;
}

} // namespace

std::uint32_t AggregateTable::intern(AggregateKind kind, std::string_view text,
                                     AggregateValue value) {
    std::string key = table_key(kind, text);
    if (const auto found = index_.find(key); found != index_.end()) {
        return found->second;
    }
    const auto index = static_cast<std::uint32_t>(entries_.size());
    entries_.push_back(Entry{kind, std::string(text), std::move(value)});
    index_.emplace(std::move(key), index);
    return index;
}

std::optional<std::uint32_t> AggregateTable::parse_and_intern(AggregateKind kind,
                                                              std::string_view text, bool count) {
    auto parsed = parse_aggregate_value(kind, text, count);
    if (!parsed) {
        return std::nullopt;
    }
    return intern(kind, text, std::move(*parsed));
}

const AggregateTable::Entry& AggregateTable::at(std::uint32_t index) const {
    static const Entry kEmpty;
    return index < entries_.size() ? entries_[index] : kEmpty;
}

bool AggregateTable::equals(const AggregateTable& other) const {
    if (entries_.size() != other.entries_.size()) {
        return false;
    }
    for (std::size_t i = 0; i < entries_.size(); ++i) {
        if (entries_[i].kind != other.entries_[i].kind ||
            entries_[i].text != other.entries_[i].text) {
            return false;
        }
    }
    return true;
}

} // namespace tessera::ui::style

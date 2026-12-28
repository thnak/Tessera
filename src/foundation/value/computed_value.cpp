// SPDX-License-Identifier: MIT

// The eight-byte typed value's float accessor and the interned keyword table.

#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/keyword.hpp"
#include "tessera/foundation/value/typed_tables.hpp"

#include <cstring>
#include <string>
#include <utility>

namespace tessera::ui::style {

float ComputedValue::as_float() const noexcept {
    float value = 0.0f;
    std::memcpy(&value, &payload, sizeof(value));
    return value;
}

std::uint32_t KeywordTable::intern(std::string_view keyword) {
    std::string key = tessera::detail::lower(keyword);
    const auto found = index_.find(key);
    if (found != index_.end()) {
        return found->second;
    }
    const auto index = static_cast<std::uint32_t>(keywords_.size());
    keywords_.push_back(key);
    ids_.push_back(keyword_of(key));
    index_.emplace(std::move(key), index);
    return index;
}

Keyword KeywordTable::keyword(std::uint32_t index) const noexcept {
    return index < ids_.size() ? ids_[index] : Keyword::Other;
}

std::string_view KeywordTable::text(std::uint32_t index) const {
    return index < keywords_.size() ? std::string_view(keywords_[index]) : std::string_view{};
}

} // namespace tessera::ui::style

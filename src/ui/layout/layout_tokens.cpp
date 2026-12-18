// SPDX-License-Identifier: MIT
//
// The CSS token helpers `apply_style` uses to read a computed value: trim, ASCII lower-case, a
// keyword comparison, and a finite-float parse. Split out of `layout_style.cpp`, which is at its
// source-size budget.
//
// `equals_keyword` exists because the obvious `lower(trim(*value)) == keyword` form materialises
// two `std::string`s per call, and `apply_style` asks the question ~32 times per node. That was 64
// allocations per node per layout pass - the largest single allocation source in a size-change
// frame (issue #735). The comparison below trims and lower-cases in place, so it allocates nothing.

#include "layout_length.hpp"
#include "layout_style.hpp"
#include "tessera/detail/text_util.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace tessera::ui::layout::detail {

bool is_keyword(style::StyleValue value, std::string_view keyword) {
    return value != nullptr && equals_keyword(*value, keyword);
}

KeywordRead read_keyword(const style::ComputedStyle& style, style::PropertyId id) {
    if (id == style::PropertyId::Count) {
        return {};
    }
    if (const auto typed = style.effective_typed(id)) {
        if (typed->tag == style::ValueTag::Keyword ||
            typed->tag == style::ValueTag::InlineKeyword) {
            return KeywordRead{style.typed_keyword(id), {}};
        }
        return {}; // a typed non-keyword value is not any keyword: no text fallback needed
    }
    // No typed entry: the raw delta (a hole/open-ended value) or the defaults' literal initial.
    return KeywordRead{{}, style.find(id)};
}

KeywordRead read_keyword(const style::ComputedStyle& style, const char* name) {
    const style::PropertyId id = style::property_id(name);
    if (id == style::PropertyId::Count) {
        return KeywordRead{{}, style.find_normalized(name)};
    }
    return read_keyword(style, id);
}

std::optional<float> number_property(const style::ComputedStyle& style, const char* name) {
    const style::PropertyId id = style::property_id(name);
    if (id == style::PropertyId::Count) {
        return std::nullopt;
    }
    const auto typed = style.effective_typed(id);
    if (!typed) {
        return std::nullopt;
    }
    if (typed->tag == style::ValueTag::Number) {
        return typed->as_float();
    }
    if (typed->tag == style::ValueTag::Integer) {
        return static_cast<float>(static_cast<std::int32_t>(typed->payload));
    }
    return std::nullopt;
}

bool is_property_keyword(const style::ComputedStyle& style, style::PropertyId id,
                         std::string_view keyword) {
    return read_keyword(style, id).is(keyword);
}

style::StyleValue keyword_or_raw(const style::ComputedStyle& style, style::PropertyId id) {
    if (id == style::PropertyId::Count) {
        return {};
    }
    if (const auto typed = style.effective_typed(id)) {
        if (typed->tag == style::ValueTag::Keyword ||
            typed->tag == style::ValueTag::InlineKeyword) {
            return style::StyleValue{style.typed_keyword(id)};
        }
        return {};
    }
    return style.find(id);
}

bool equals_keyword(std::string_view value, std::string_view keyword) noexcept {
    const auto is_space = [](char c) { return std::isspace(static_cast<unsigned char>(c)) != 0; };
    std::size_t first = 0;
    std::size_t last = value.size();
    while (first < last && is_space(value[first])) {
        ++first;
    }
    while (last > first && is_space(value[last - 1])) {
        --last;
    }
    if (last - first != keyword.size()) {
        return false;
    }
    for (std::size_t i = 0; i < keyword.size(); ++i) {
        const char c = value[first + i];
        const char lowered = c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c;
        if (lowered != keyword[i]) {
            return false;
        }
    }
    return true;
}

} // namespace tessera::ui::layout::detail

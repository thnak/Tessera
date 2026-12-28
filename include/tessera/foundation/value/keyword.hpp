// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>

namespace tessera::ui::style {

// A keyword the layout, paint and frame passes compare against. A stylesheet keyword is classified
// once, when its table interns it, so a pass compares a number. `Other` is every keyword no pass
// asks about.
enum class Keyword : std::uint8_t {
    Other,
#define TESSERA_STYLE_KEYWORD(name, text) name,
#include "tessera/foundation/value/keyword_list.def"
#undef TESSERA_STYLE_KEYWORD
};

namespace detail {
inline constexpr std::string_view kKeywordText[] = {
#define TESSERA_STYLE_KEYWORD(name, text) text,
#include "tessera/foundation/value/keyword_list.def"
#undef TESSERA_STYLE_KEYWORD
};
} // namespace detail

// The keyword spelled `text`, which is lower case with no surrounding space.
[[nodiscard]] constexpr Keyword keyword_of(std::string_view text) noexcept {
    std::size_t low = 0;
    std::size_t high = sizeof(detail::kKeywordText) / sizeof(detail::kKeywordText[0]);
    while (low < high) {
        const std::size_t middle = low + ((high - low) / 2);
        if (detail::kKeywordText[middle] == text) {
            return static_cast<Keyword>(middle + 1);
        }
        if (detail::kKeywordText[middle] < text) {
            low = middle + 1;
        } else {
            high = middle;
        }
    }
    return Keyword::Other;
}

// A keyword named in source: a literal resolves when the code is compiled, and one that is not
// listed does not compile (throwing is not a constant expression).
struct KeywordRef {
    Keyword id;

    consteval KeywordRef(const char* text) // NOLINT(google-explicit-constructor)
        : id(keyword_of(text)) {
        if (id == Keyword::Other) {
            throw "not a listed keyword";
        }
    }
    constexpr KeywordRef(Keyword value) noexcept // NOLINT(google-explicit-constructor)
        : id(value) {}
};

[[nodiscard]] constexpr bool keyword_equals(Keyword value, KeywordRef keyword) noexcept {
    return value == keyword.id;
}

} // namespace tessera::ui::style

// SPDX-License-Identifier: MIT

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace tessera::ui::style::detail {

// The name an identifier token spells once its escapes are resolved (CSS Syntax 3 section 4.3.7):
// `md\:flex` is `md:flex`, `\32 xl` is `2xl`. Selectors compare names, and utility CSS escapes the
// `:`, `/`, `[` and `.` in its class names.
[[nodiscard]] inline std::string unescape_identifier(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    const auto hex = [](char c) -> int {
        if (c >= '0' && c <= '9') {
            return c - '0';
        }
        if (c >= 'a' && c <= 'f') {
            return c - 'a' + 10;
        }
        return c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    };
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\\' || i + 1 >= text.size()) {
            out += text[i];
            continue;
        }
        ++i;
        if (hex(text[i]) < 0) {
            out += text[i];
            continue;
        }
        std::uint32_t code = 0;
        for (int digits = 0; digits < 6 && i < text.size() && hex(text[i]) >= 0; ++digits, ++i) {
            code = code * 16 + static_cast<std::uint32_t>(hex(text[i]));
        }
        // One whitespace after a hex escape belongs to it.
        if (i >= text.size() || (text[i] != ' ' && text[i] != '\t' && text[i] != '\n')) {
            --i;
        }
        if (code == 0 || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) {
            code = 0xFFFD;
        }
        if (code < 0x80) {
            out += static_cast<char>(code);
            continue;
        }
        const int extra = code < 0x800 ? 1 : code < 0x10000 ? 2 : 3;
        const std::uint32_t lead = extra == 1 ? 0xC0U : extra == 2 ? 0xE0U : 0xF0U;
        out += static_cast<char>(lead | (code >> (6 * extra)));
        for (int shift = 6 * (extra - 1); shift >= 0; shift -= 6) {
            out += static_cast<char>(0x80U | ((code >> shift) & 0x3FU));
        }
    }
    return out;
}

} // namespace tessera::ui::style::detail

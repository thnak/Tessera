// SPDX-License-Identifier: MIT

#include "tessera/appfw/shell_url.hpp"

#include <cstddef>

namespace tessera::appfw {
namespace {

[[nodiscard]] bool is_alpha(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

[[nodiscard]] char lower(char c) noexcept {
    return (c >= 'A' && c <= 'Z') ? static_cast<char>(c - 'A' + 'a') : c;
}

// Strict UTF-8: no overlong forms, no surrogates, nothing above U+10FFFF. Returns false at the
// first bad sequence; `control` is set when a C0, DEL or C1 code point is seen.
[[nodiscard]] bool scan_utf8(std::string_view text, bool& control) noexcept {
    std::size_t i = 0;
    while (i < text.size()) {
        const auto b0 = static_cast<unsigned char>(text[i]);
        if (b0 < 0x80) {
            control = control || b0 < 0x20 || b0 == 0x7F;
            ++i;
            continue;
        }
        std::size_t extra = 0;
        std::uint32_t code = 0;
        std::uint32_t minimum = 0;
        if (b0 >= 0xC2 && b0 <= 0xDF) {
            extra = 1;
            code = b0 & 0x1Fu;
            minimum = 0x80;
        } else if (b0 >= 0xE0 && b0 <= 0xEF) {
            extra = 2;
            code = b0 & 0x0Fu;
            minimum = 0x800;
        } else if (b0 >= 0xF0 && b0 <= 0xF4) {
            extra = 3;
            code = b0 & 0x07u;
            minimum = 0x10000;
        } else {
            return false;
        }
        if (i + extra >= text.size()) {
            return false;
        }
        for (std::size_t k = 1; k <= extra; ++k) {
            const auto bk = static_cast<unsigned char>(text[i + k]);
            if ((bk & 0xC0) != 0x80) {
                return false;
            }
            code = (code << 6) | (bk & 0x3Fu);
        }
        if (code < minimum || code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) {
            return false;
        }
        control = control || (code >= 0x80 && code <= 0x9F);
        i += extra + 1;
    }
    return true;
}

} // namespace

UrlRejection check_open_url(std::string_view url) noexcept {
    if (url.empty()) {
        return UrlRejection::Empty;
    }
    bool control = false;
    if (!scan_utf8(url, control)) {
        return UrlRejection::InvalidUtf8;
    }
    if (control) {
        return UrlRejection::ControlCharacter;
    }
    // RFC 3986: ALPHA *( ALPHA / DIGIT / "+" / "-" / "." ) ":".
    if (!is_alpha(url.front())) {
        return UrlRejection::NoScheme;
    }
    std::size_t end = 1;
    while (end < url.size()) {
        const char c = url[end];
        if (is_alpha(c) || (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.') {
            ++end;
            continue;
        }
        break;
    }
    if (end >= url.size() || url[end] != ':' || end < 2) {
        return UrlRejection::NoScheme;
    }
    if (end == 4 && lower(url[0]) == 'f' && lower(url[1]) == 'i' && lower(url[2]) == 'l' &&
        lower(url[3]) == 'e') {
        return UrlRejection::FileScheme;
    }
    return UrlRejection::None;
}

} // namespace tessera::appfw

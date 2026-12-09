// SPDX-License-Identifier: MIT
//
// The text forms `useStorage` and `useStorageJson` store (ADR-110, docs/specs/dom-substitutes-v1.md
// section 10). Pure, header-only, no allocation beyond the returned string, so a generated base can
// include it without linking the storage module.
//
//   * `useStorage(key, "x")` keeps the string as is (what `localStorage.setItem` stores).
//   * `useStorageJson(key, v)` keeps JSON text of a scalar: `"quoted \"string\""`, `42`, `1.5`,
//     `true`. A decode that does not parse returns false and leaves the value alone, so a corrupt
//     or foreign entry keeps the default instead of crashing.

#pragma once

#include <charconv>
#include <cstdint>
#include <string>
#include <string_view>
#include <system_error>

namespace tessera::appfw {

[[nodiscard]] inline std::string state_json_encode(std::string_view value) {
    std::string out = "\"";
    for (const char c : value) {
        switch (c) {
        case '"':
            out += "\\\"";
            break;
        case '\\':
            out += "\\\\";
            break;
        case '\n':
            out += "\\n";
            break;
        case '\r':
            out += "\\r";
            break;
        case '\t':
            out += "\\t";
            break;
        default:
            if (static_cast<unsigned char>(c) < 0x20) {
                static constexpr char kHex[] = "0123456789abcdef";
                out += "\\u00";
                out += kHex[(static_cast<unsigned char>(c) >> 4) & 0xF];
                out += kHex[static_cast<unsigned char>(c) & 0xF];
            } else {
                out += c;
            }
        }
    }
    out += '"';
    return out;
}
[[nodiscard]] inline std::string state_json_encode(const std::string& value) {
    return state_json_encode(std::string_view(value));
}
[[nodiscard]] inline std::string state_json_encode(const char* value) {
    return state_json_encode(std::string_view(value));
}
[[nodiscard]] inline std::string state_json_encode(bool value) {
    return value ? "true" : "false";
}
[[nodiscard]] inline std::string state_json_encode(std::int32_t value) {
    return std::to_string(value);
}
[[nodiscard]] inline std::string state_json_encode(std::int64_t value) {
    return std::to_string(value);
}
[[nodiscard]] inline std::string state_json_encode(double value) {
    char buffer[64];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    return std::string(buffer, result.ec == std::errc{} ? result.ptr : buffer);
}
[[nodiscard]] inline std::string state_json_encode(float value) {
    return state_json_encode(static_cast<double>(value));
}

namespace state_codec_detail {

[[nodiscard]] inline std::string_view trim(std::string_view text) {
    while (!text.empty() && (text.front() == ' ' || text.front() == '\t' || text.front() == '\n' ||
                             text.front() == '\r')) {
        text.remove_prefix(1);
    }
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\n' ||
                             text.back() == '\r')) {
        text.remove_suffix(1);
    }
    return text;
}

[[nodiscard]] inline int hex_digit(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return 10 + c - 'a';
    }
    if (c >= 'A' && c <= 'F') {
        return 10 + c - 'A';
    }
    return -1;
}

inline void append_utf8(std::string& out, unsigned code) {
    if (code < 0x80) {
        out += static_cast<char>(code);
    } else if (code < 0x800) {
        out += static_cast<char>(0xC0 | (code >> 6));
        out += static_cast<char>(0x80 | (code & 0x3F));
    } else {
        out += static_cast<char>(0xE0 | (code >> 12));
        out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (code & 0x3F));
    }
}

} // namespace state_codec_detail

[[nodiscard]] inline bool state_json_decode(std::string_view text, std::string& out) {
    text = state_codec_detail::trim(text);
    if (text.size() < 2 || text.front() != '"' || text.back() != '"') {
        return false;
    }
    text = text.substr(1, text.size() - 2);
    std::string value;
    for (std::size_t i = 0; i < text.size(); ++i) {
        const char c = text[i];
        if (c == '"') {
            return false; // an unescaped quote inside: not one JSON string
        }
        if (c != '\\') {
            value += c;
            continue;
        }
        if (++i >= text.size()) {
            return false;
        }
        switch (text[i]) {
        case '"':
        case '\\':
        case '/':
            value += text[i];
            break;
        case 'n':
            value += '\n';
            break;
        case 'r':
            value += '\r';
            break;
        case 't':
            value += '\t';
            break;
        case 'b':
            value += '\b';
            break;
        case 'f':
            value += '\f';
            break;
        case 'u': {
            unsigned code = 0;
            for (int k = 1; k <= 4; ++k) {
                if (i + static_cast<std::size_t>(k) >= text.size()) {
                    return false;
                }
                const int digit =
                    state_codec_detail::hex_digit(text[i + static_cast<std::size_t>(k)]);
                if (digit < 0) {
                    return false;
                }
                code = code * 16 + static_cast<unsigned>(digit);
            }
            state_codec_detail::append_utf8(value, code);
            i += 4;
            break;
        }
        default:
            return false;
        }
    }
    out = std::move(value);
    return true;
}

[[nodiscard]] inline bool state_json_decode(std::string_view text, bool& out) {
    text = state_codec_detail::trim(text);
    if (text == "true") {
        out = true;
        return true;
    }
    if (text == "false") {
        out = false;
        return true;
    }
    return false;
}

template<typename Integer>
[[nodiscard]] inline bool state_json_decode_integer(std::string_view text, Integer& out) {
    text = state_codec_detail::trim(text);
    Integer value{};
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        return false;
    }
    out = value;
    return true;
}
[[nodiscard]] inline bool state_json_decode(std::string_view text, std::int32_t& out) {
    return state_json_decode_integer(text, out);
}
[[nodiscard]] inline bool state_json_decode(std::string_view text, std::int64_t& out) {
    return state_json_decode_integer(text, out);
}
[[nodiscard]] inline bool state_json_decode(std::string_view text, double& out) {
    text = state_codec_detail::trim(text);
    double value = 0.0;
    const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
    if (text.empty() || result.ec != std::errc{} || result.ptr != text.data() + text.size()) {
        return false;
    }
    out = value;
    return true;
}
[[nodiscard]] inline bool state_json_decode(std::string_view text, float& out) {
    double wide = 0.0;
    if (!state_json_decode(text, wide)) {
        return false;
    }
    out = static_cast<float>(wide);
    return true;
}

} // namespace tessera::appfw

// SPDX-License-Identifier: MIT
//
// Spelling rules for project-derived text that reaches generated C++ (docs/design/security.md
// section 2: project files are untrusted input). `ui/services.json` `cpp.type`/`cpp.header`,
// `tessera.json` `codegen.namespace`, `ui/elements.json` `id`/`cppClass`/`source` and embedded
// asset names are all copied into generated sources, so each is validated against the smallest
// grammar its use needs and escaped again at emission.
//
// Header-only and dependency-free on purpose: the JSON readers, the IR validator, codegen and the
// codegen CLI all see this one implementation, so a rule cannot drift between the layer that
// rejects a value and the layer that emits it.
#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace tessera::compiler::spelling {

namespace detail {

[[nodiscard]] constexpr bool is_ident_start(char character) noexcept {
    return (character >= 'A' && character <= 'Z') || (character >= 'a' && character <= 'z') ||
           character == '_';
}

[[nodiscard]] constexpr bool is_ident_char(char character) noexcept {
    return is_ident_start(character) || (character >= '0' && character <= '9');
}

[[nodiscard]] constexpr bool is_control(unsigned char byte) noexcept {
    return byte < 0x20 || byte == 0x7f;
}

// The practical C++ type spellings a service interface may have: an optional leading `::`, an
// optional `const`, a qualified name, optional template arguments and trailing `const`, `*` and
// `&`. Recursive only through template arguments, and bounded there, so a hostile spelling cannot
// exhaust the stack.
class TypeParser {
public:
    explicit TypeParser(std::string_view text) noexcept
        : text_(text) {}

    [[nodiscard]] bool parse() {
        if (!type(0)) {
            return false;
        }
        skip_space();
        return position_ == text_.size();
    }

private:
    static constexpr int kMaxDepth = 16;

    void skip_space() noexcept {
        while (position_ < text_.size() && (text_[position_] == ' ' || text_[position_] == '\t')) {
            ++position_;
        }
    }

    [[nodiscard]] bool identifier() {
        skip_space();
        if (position_ >= text_.size() || !is_ident_start(text_[position_])) {
            return false;
        }
        while (position_ < text_.size() && is_ident_char(text_[position_])) {
            ++position_;
        }
        return true;
    }

    [[nodiscard]] bool qualified_name() {
        skip_space();
        if (position_ + 1 < text_.size() && text_[position_] == ':' &&
            text_[position_ + 1] == ':') {
            position_ += 2;
        }
        if (!identifier()) {
            return false;
        }
        while (position_ + 1 < text_.size() && text_[position_] == ':' &&
               text_[position_ + 1] == ':') {
            position_ += 2;
            if (!identifier()) {
                return false;
            }
        }
        return true;
    }

    // `const` as a whole word; an identifier that merely starts with it (`constant`) is not one.
    [[nodiscard]] bool keyword(std::string_view word) {
        const std::size_t saved = position_;
        skip_space();
        if (text_.substr(position_, word.size()) != word) {
            position_ = saved;
            return false;
        }
        position_ += word.size();
        if (position_ < text_.size() && is_ident_char(text_[position_])) {
            position_ = saved;
            return false;
        }
        return true;
    }

    [[nodiscard]] bool template_arguments(int depth) {
        if (depth > kMaxDepth || position_ >= text_.size() || text_[position_] != '<') {
            return false;
        }
        ++position_;
        if (!type(depth + 1)) {
            return false;
        }
        skip_space();
        while (position_ < text_.size() && text_[position_] == ',') {
            ++position_;
            if (!type(depth + 1)) {
                return false;
            }
            skip_space();
        }
        if (position_ >= text_.size() || text_[position_] != '>') {
            return false;
        }
        ++position_;
        return true;
    }

    [[nodiscard]] bool type(int depth) {
        if (depth > kMaxDepth) {
            return false;
        }
        skip_space();
        (void)keyword("const");
        if (!qualified_name()) {
            return false;
        }
        skip_space();
        if (position_ < text_.size() && text_[position_] == '<' && !template_arguments(depth)) {
            return false;
        }
        while (true) {
            const std::size_t before = position_;
            skip_space();
            if (position_ < text_.size() && (text_[position_] == '*' || text_[position_] == '&')) {
                ++position_;
                continue;
            }
            if (keyword("const")) {
                continue;
            }
            position_ = before;
            break;
        }
        return true;
    }

    std::string_view text_;
    std::size_t position_ = 0;
};

} // namespace detail

// A C++ identifier: a letter or `_`, then letters, digits and `_`.
[[nodiscard]] inline bool is_identifier(std::string_view text) {
    if (text.empty() || !detail::is_ident_start(text.front())) {
        return false;
    }
    for (const char character : text) {
        if (!detail::is_ident_char(character)) {
            return false;
        }
    }
    return true;
}

// A dotted identifier, `ident(.ident)*`: the element `id` form (`Gauge`, `acme.Gauge`). A dot is
// the only separator, so a value cannot name a namespace, close a comment or start a declaration.
[[nodiscard]] inline bool is_dotted_identifier(std::string_view text) {
    if (text.empty()) {
        return false;
    }
    std::size_t start = 0;
    while (true) {
        const std::size_t dot = text.find('.', start);
        const std::string_view segment = text.substr(
            start, dot == std::string_view::npos ? std::string_view::npos : dot - start);
        if (!is_identifier(segment)) {
            return false;
        }
        if (dot == std::string_view::npos) {
            return true;
        }
        start = dot + 1;
    }
}

// `ident(::ident)*`, with an optional leading `::`. This is a namespace and a class spelling.
[[nodiscard]] inline bool is_qualified_identifier(std::string_view text) {
    if (text.empty()) {
        return false;
    }
    std::size_t position = 0;
    if (text.size() >= 2 && text[0] == ':' && text[1] == ':') {
        position = 2;
    }
    while (true) {
        const std::size_t start = position;
        while (position < text.size() && detail::is_ident_char(text[position])) {
            ++position;
        }
        if (start == position || !detail::is_ident_start(text[start])) {
            return false;
        }
        if (position == text.size()) {
            return true;
        }
        if (position + 1 >= text.size() || text[position] != ':' || text[position + 1] != ':') {
            return false;
        }
        position += 2;
        if (position == text.size()) {
            return false;
        }
    }
}

// The C++ spelling of a service interface: a qualified name with optional `const`, template
// arguments and `*`/`&`. Rejects every byte that could turn the value into a statement or a second
// declaration (`"`, `\`, `#`, `;`, `{`, `}`, newlines and the other control bytes).
[[nodiscard]] inline bool is_cpp_type_spelling(std::string_view text) {
    if (text.empty() || text.size() > 512) {
        return false;
    }
    for (const char character : text) {
        const auto byte = static_cast<unsigned char>(character);
        if (detail::is_control(byte) || character == '"' || character == '\\' || character == '#' ||
            character == ';' || character == '{' || character == '}') {
            return false;
        }
    }
    return detail::TypeParser(text).parse();
}

// A project-relative include path: `/`-separated, no empty, `.` or `..` segment, not absolute, and
// no byte that can close the `#include "..."` directive or start a new one.
[[nodiscard]] inline bool is_include_path(std::string_view path) {
    if (path.empty() || path.size() > 512) {
        return false;
    }
    if (path.front() == '/' || path.front() == '\\') {
        return false;
    }
    if (path.size() > 1 && path[1] == ':') { // a drive letter
        return false;
    }
    std::size_t start = 0;
    while (true) {
        const std::size_t slash = path.find('/', start);
        const std::string_view segment = path.substr(
            start, slash == std::string_view::npos ? std::string_view::npos : slash - start);
        if (segment.empty() || segment == "." || segment == "..") {
            return false;
        }
        for (const char character : segment) {
            const auto byte = static_cast<unsigned char>(character);
            if (detail::is_control(byte) || character == '"' || character == '\\' ||
                character == '\'' || character == '#' || character == ';' || character == '{' ||
                character == '}') {
                return false;
            }
        }
        if (slash == std::string_view::npos) {
            return true;
        }
        start = slash + 1;
    }
}

// The body of a C++ string literal, with `"`, `\`, the common whitespace escapes and every control
// byte escaped. The defence-in-depth half of the spelling rules above: even a value that reached
// emission without validation cannot break out of its literal.
[[nodiscard]] inline std::string escape_cpp_string(std::string_view text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (const char raw : text) {
        const auto byte = static_cast<unsigned char>(raw);
        switch (byte) {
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
            if (detail::is_control(byte)) {
                out += '\\';
                out += static_cast<char>('0' + ((byte >> 6) & 0x7));
                out += static_cast<char>('0' + ((byte >> 3) & 0x7));
                out += static_cast<char>('0' + (byte & 0x7));
            } else {
                out += static_cast<char>(byte);
            }
        }
    }
    return out;
}

// One double-quoted C++ string literal containing `text`.
[[nodiscard]] inline std::string cpp_string_literal(std::string_view text) {
    return "\"" + escape_cpp_string(text) + "\"";
}

} // namespace tessera::compiler::spelling

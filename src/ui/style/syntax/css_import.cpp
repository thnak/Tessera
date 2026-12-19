// SPDX-License-Identifier: MIT

#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/syntax/css_import.hpp"

#include <cstddef>

namespace tessera::ui::style {

namespace {

using tessera::detail::lower;

std::string trimmed(std::string_view value) {
    return std::string(tessera::detail::trim(value));
}

bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f';
}

bool is_ident_char(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' ||
           c == '_';
}

// The text of the balanced group whose `(` is at `text[open]`, and the index just past its `)`.
// Quotes inside the group are skipped so a `)` in a string does not close it.
bool read_group(std::string_view text, std::size_t open, std::string& inner, std::size_t& after) {
    int depth = 0;
    char quote = 0;
    for (std::size_t i = open; i < text.size(); ++i) {
        const char c = text[i];
        if (quote != 0) {
            if (c == '\\') {
                ++i;
            } else if (c == quote) {
                quote = 0;
            }
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '(') {
            ++depth;
        } else if (c == ')') {
            --depth;
            if (depth == 0) {
                inner = std::string(text.substr(open + 1, i - open - 1));
                after = i + 1;
                return true;
            }
        }
    }
    return false;
}

// A quoted string at `text[0]`: the unescaped content, and the index just past the closing quote.
bool read_string(std::string_view text, std::string& out, std::size_t& after) {
    const char quote = text.front();
    out.clear();
    for (std::size_t i = 1; i < text.size(); ++i) {
        if (text[i] == '\\' && i + 1 < text.size()) {
            out.push_back(text[++i]);
        } else if (text[i] == quote) {
            after = i + 1;
            return true;
        } else {
            out.push_back(text[i]);
        }
    }
    return false;
}

bool read_specifier(std::string_view text, std::string& specifier, std::size_t& after) {
    if (text.empty()) {
        return false;
    }
    if (text.front() == '"' || text.front() == '\'') {
        return read_string(text, specifier, after);
    }
    if (text.size() > 4 && lower(text.substr(0, 4)) == "url(") {
        std::string inner;
        if (!read_group(text, 3, inner, after)) {
            return false;
        }
        inner = trimmed(inner);
        if (!inner.empty() && (inner.front() == '"' || inner.front() == '\'')) {
            std::size_t consumed = 0;
            return read_string(inner, specifier, consumed) &&
                   trimmed(inner.substr(consumed)).empty();
        }
        specifier = std::move(inner);
        return true;
    }
    return false;
}

// True when `text` starts with the case-insensitive keyword `word` and the next character does not
// continue an identifier, so `layered` is a media type, not the `layer` keyword.
bool starts_with_keyword(std::string_view text, std::string_view word) {
    if (text.size() < word.size() || lower(text.substr(0, word.size())) != word) {
        return false;
    }
    return text.size() == word.size() || !is_ident_char(text[word.size()]);
}

} // namespace

ImportPreludeResult parse_import_prelude(std::string_view prelude) {
    ImportPreludeResult result;
    const std::string owned = trimmed(prelude);
    std::string_view text = owned;

    std::size_t after = 0;
    if (!read_specifier(text, result.prelude.specifier, after)) {
        result.error = "expected a quoted string or url() after @import";
        return result;
    }
    if (result.prelude.specifier.empty()) {
        result.error = "the @import target is empty";
        return result;
    }
    text.remove_prefix(after);

    const auto skip_space = [&text] {
        while (!text.empty() && is_space(text.front())) {
            text.remove_prefix(1);
        }
    };
    skip_space();

    if (starts_with_keyword(text, "layer")) {
        result.prelude.has_layer = true;
        text.remove_prefix(5);
        if (!text.empty() && text.front() == '(') {
            std::string inner;
            if (!read_group(text, 0, inner, after)) {
                result.error = "unterminated layer(...) in @import";
                return result;
            }
            result.prelude.layer_name = trimmed(inner);
            if (result.prelude.layer_name.empty()) {
                result.error = "layer() in @import needs a name";
                return result;
            }
            text.remove_prefix(after);
        }
        skip_space();
    }

    if (starts_with_keyword(text, "supports") && text.size() > 8 && text[8] == '(') {
        std::string inner;
        if (!read_group(text, 8, inner, after)) {
            result.error = "unterminated supports(...) in @import";
            return result;
        }
        result.prelude.has_supports = true;
        result.prelude.supports = trimmed(inner);
        text.remove_prefix(after);
        skip_space();
    }

    result.prelude.media = trimmed(text);
    result.ok = true;
    return result;
}

} // namespace tessera::ui::style

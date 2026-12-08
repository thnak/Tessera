// SPDX-License-Identifier: MIT

#include "sx_parse.hpp"

#include <cctype>
#include <cstddef>

namespace tessera::port_check {
namespace {

constexpr int kMaxDepth = 16;

bool is_ident_char(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) != 0 || c == '_' || c == '$';
}

class Reader {
public:
    explicit Reader(std::string_view text)
        : text_(text) {}

    SxParse run() {
        SxParse out;
        skip_space();
        if (peek() != '{') {
            read_arrow_head(out);
        }
        skip_space();
        if (out.error.empty() && !parse_object(out.entries, 0, out.error)) {
            if (out.error.empty()) {
                out.error = "expected an object literal";
            }
        }
        return out;
    }

private:
    char peek() const {
        return pos_ < text_.size() ? text_[pos_] : '\0';
    }

    void skip_space() {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (std::isspace(static_cast<unsigned char>(c)) != 0) {
                ++pos_;
            } else if (text_.substr(pos_, 2) == "//") {
                while (pos_ < text_.size() && text_[pos_] != '\n') {
                    ++pos_;
                }
            } else if (text_.substr(pos_, 2) == "/*") {
                const std::size_t end = text_.find("*/", pos_ + 2);
                pos_ = end == std::string_view::npos ? text_.size() : end + 2;
            } else {
                return;
            }
        }
    }

    // `(theme) =>`, `theme =>` or `({ theme }) =>` up to the object, which may sit in parentheses.
    void read_arrow_head(SxParse& out) {
        const std::size_t arrow = text_.find("=>", pos_);
        if (arrow == std::string_view::npos) {
            out.error = "expected an object literal or an arrow function returning one";
            return;
        }
        std::string name;
        for (std::size_t i = pos_; i < arrow; ++i) {
            if (is_ident_char(text_[i])) {
                name += text_[i];
            } else if (!name.empty()) {
                break;
            }
        }
        if (!name.empty()) {
            out.theme_name = name;
        }
        pos_ = arrow + 2;
        skip_space();
        if (peek() == '(') {
            ++pos_;
            skip_space();
        }
    }

    // Skips one quoted string or template literal starting at the opening quote.
    void skip_quoted() {
        const char quote = text_[pos_++];
        while (pos_ < text_.size() && text_[pos_] != quote) {
            if (text_[pos_] == '\\') {
                ++pos_;
            } else if (quote == '`' && text_.substr(pos_, 2) == "${") {
                pos_ += 2;
                skip_balanced_braces();
                continue;
            }
            ++pos_;
        }
        if (pos_ < text_.size()) {
            ++pos_;
        }
    }

    // After a `${`: to just past the matching `}`.
    void skip_balanced_braces() {
        int depth = 1;
        while (pos_ < text_.size() && depth > 0) {
            const char c = text_[pos_];
            if (c == '"' || c == '\'' || c == '`') {
                skip_quoted();
                continue;
            }
            depth += c == '{' ? 1 : (c == '}' ? -1 : 0);
            ++pos_;
        }
    }

    // A value expression, to the next top-level `,` or the closing `}` (neither consumed).
    std::string read_expression() {
        const std::size_t begin = pos_;
        int depth = 0;
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == '"' || c == '\'' || c == '`') {
                skip_quoted();
                continue;
            }
            if (depth == 0 && (c == ',' || c == '}')) {
                break;
            }
            depth += (c == '(' || c == '[' || c == '{') ? 1 : 0;
            depth -= (c == ')' || c == ']' || c == '}') ? 1 : 0;
            ++pos_;
        }
        return trim(text_.substr(begin, pos_ - begin));
    }

    static std::string trim(std::string_view s) {
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.front())) != 0) {
            s.remove_prefix(1);
        }
        while (!s.empty() && std::isspace(static_cast<unsigned char>(s.back())) != 0) {
            s.remove_suffix(1);
        }
        return std::string(s);
    }

    bool read_key(SxEntry& entry, std::string& error) {
        const char c = peek();
        if (c == '"' || c == '\'') {
            const std::size_t begin = pos_ + 1;
            skip_quoted();
            entry.key = std::string(text_.substr(begin, pos_ - begin - 1));
            entry.key_is_string = true;
        } else if (c == '[') {
            const std::size_t begin = ++pos_;
            while (pos_ < text_.size() && text_[pos_] != ']') {
                ++pos_;
            }
            entry.key = trim(text_.substr(begin, pos_ - begin));
            entry.computed = true;
            ++pos_;
        } else if (is_ident_char(c)) {
            const std::size_t begin = pos_;
            while (pos_ < text_.size() && is_ident_char(text_[pos_])) {
                ++pos_;
            }
            entry.key = std::string(text_.substr(begin, pos_ - begin));
        } else {
            error = "unexpected character in an object key";
            return false;
        }
        return true;
    }

    bool parse_object(std::vector<SxEntry>& out, int depth, std::string& error) {
        if (depth > kMaxDepth) {
            error = "object nesting is too deep";
            return false;
        }
        if (peek() != '{') {
            return false;
        }
        ++pos_;
        for (;;) {
            skip_space();
            if (pos_ >= text_.size()) {
                error = "unterminated object literal";
                return false;
            }
            if (peek() == '}') {
                ++pos_;
                return true;
            }
            SxEntry entry;
            if (text_.substr(pos_, 3) == "...") {
                pos_ += 3;
                entry.spread = true;
                entry.value = read_expression();
            } else {
                if (!read_key(entry, error)) {
                    return false;
                }
                skip_space();
                if (peek() == ':') {
                    ++pos_;
                    skip_space();
                    if (peek() == '{') {
                        entry.is_object = true;
                        if (!parse_object(entry.children, depth + 1, error)) {
                            return false;
                        }
                    } else {
                        entry.value = read_expression();
                    }
                } else {
                    entry.value = entry.key; // shorthand `{ width }`
                }
            }
            out.push_back(std::move(entry));
            skip_space();
            if (peek() == ',') {
                ++pos_;
            }
        }
    }

    std::string_view text_;
    std::size_t pos_ = 0;
};

} // namespace

SxParse parse_sx_object(std::string_view text) {
    return Reader(text).run();
}

} // namespace tessera::port_check

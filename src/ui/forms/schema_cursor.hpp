// SPDX-License-Identifier: MIT
//
// Tolerant scanner for the zod subset (ADR-107): identifiers, literals, balanced skipping. It
// never evaluates anything and every loop consumes input, so malformed text cannot hang it.

#pragma once

#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::forms::detail {

enum class ArgKind : std::uint8_t { Number, String, Regex, Strings, Bool, Object, Other };

struct Arg {
    ArgKind kind = ArgKind::Other;
    double number = 0.0;
    std::string text;              // string value, regex body, or object "message"
    std::string flags;             // regex flags
    std::vector<std::string> list; // string array
    bool boolean = false;
};

class Cursor {
public:
    explicit Cursor(std::string_view text)
        : text_(text) {}

    void skip_ws() {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (std::isspace(static_cast<unsigned char>(c)) != 0) {
                ++pos_;
            } else if (c == '/' && pos_ + 1 < text_.size() && text_[pos_ + 1] == '/') {
                while (pos_ < text_.size() && text_[pos_] != '\n') {
                    ++pos_;
                }
            } else if (c == '/' && pos_ + 1 < text_.size() && text_[pos_ + 1] == '*') {
                const std::size_t end = text_.find("*/", pos_ + 2);
                pos_ = end == std::string_view::npos ? text_.size() : end + 2;
            } else {
                break;
            }
        }
    }
    [[nodiscard]] bool at_end() {
        skip_ws();
        return pos_ >= text_.size();
    }
    [[nodiscard]] char peek() {
        skip_ws();
        return pos_ < text_.size() ? text_[pos_] : '\0';
    }
    bool eat(char c) {
        if (peek() == c) {
            ++pos_;
            return true;
        }
        return false;
    }
    std::optional<std::string> ident() {
        skip_ws();
        const std::size_t start = pos_;
        while (pos_ < text_.size() && (std::isalnum(static_cast<unsigned char>(text_[pos_])) != 0 ||
                                       text_[pos_] == '_' || text_[pos_] == '$')) {
            ++pos_;
        }
        if (pos_ == start || std::isdigit(static_cast<unsigned char>(text_[start])) != 0) {
            pos_ = start;
            return std::nullopt;
        }
        return std::string(text_.substr(start, pos_ - start));
    }
    std::optional<std::string> string_lit() {
        skip_ws();
        if (pos_ >= text_.size() || (text_[pos_] != '"' && text_[pos_] != '\'')) {
            return std::nullopt;
        }
        const char quote = text_[pos_++];
        std::string out;
        while (pos_ < text_.size() && text_[pos_] != quote) {
            if (text_[pos_] == '\\' && pos_ + 1 < text_.size()) {
                ++pos_;
                const char e = text_[pos_];
                out.push_back(e == 'n' ? '\n' : e == 't' ? '\t' : e);
            } else {
                out.push_back(text_[pos_]);
            }
            ++pos_;
        }
        if (pos_ >= text_.size()) {
            return std::nullopt;
        }
        ++pos_;
        return out;
    }
    std::optional<double> number_lit() {
        skip_ws();
        const std::size_t start = pos_;
        if (pos_ < text_.size() && (text_[pos_] == '-' || text_[pos_] == '+')) {
            ++pos_;
        }
        const std::size_t digits = pos_;
        while (pos_ < text_.size() &&
               (std::isdigit(static_cast<unsigned char>(text_[pos_])) != 0 || text_[pos_] == '.' ||
                text_[pos_] == 'e' || text_[pos_] == 'E' || text_[pos_] == '_')) {
            ++pos_;
        }
        if (pos_ == digits) {
            pos_ = start;
            return std::nullopt;
        }
        std::string clean;
        for (char c : text_.substr(start, pos_ - start)) {
            if (c != '_') {
                clean.push_back(c);
            }
        }
        char* end = nullptr;
        const double value = std::strtod(clean.c_str(), &end);
        if (end == clean.c_str()) {
            pos_ = start;
            return std::nullopt;
        }
        return value;
    }
    // Skips one expression up to a top-level ',' ')' '}' ']' without consuming it.
    bool skip_value() {
        skip_ws();
        int depth = 0;
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == '"' || c == '\'' || c == '`') {
                ++pos_;
                while (pos_ < text_.size() && text_[pos_] != c) {
                    pos_ += (text_[pos_] == '\\') ? 2 : 1;
                }
                ++pos_;
                continue;
            }
            if (c == '(' || c == '[' || c == '{') {
                ++depth;
            } else if (c == ')' || c == ']' || c == '}') {
                if (depth == 0) {
                    return true;
                }
                --depth;
            } else if (c == ',' && depth == 0) {
                return true;
            }
            ++pos_;
        }
        return depth == 0;
    }
    std::optional<Arg> regex_lit() {
        skip_ws();
        if (pos_ >= text_.size() || text_[pos_] != '/') {
            return std::nullopt;
        }
        const std::size_t save = pos_++;
        Arg arg;
        arg.kind = ArgKind::Regex;
        bool in_class = false;
        while (pos_ < text_.size() && (in_class || text_[pos_] != '/')) {
            const char c = text_[pos_];
            if (c == '\n') {
                pos_ = save;
                return std::nullopt;
            }
            if (c == '\\' && pos_ + 1 < text_.size()) {
                arg.text.push_back(c);
                ++pos_;
            } else if (c == '[') {
                in_class = true;
            } else if (c == ']') {
                in_class = false;
            }
            arg.text.push_back(text_[pos_++]);
        }
        if (pos_ >= text_.size()) {
            pos_ = save;
            return std::nullopt;
        }
        ++pos_;
        while (pos_ < text_.size() && std::isalpha(static_cast<unsigned char>(text_[pos_])) != 0) {
            arg.flags.push_back(text_[pos_++]);
        }
        return arg;
    }

    Arg parse_arg() {
        Arg arg;
        const char c = peek();
        if (c == '"' || c == '\'') {
            if (auto s = string_lit()) {
                arg.kind = ArgKind::String;
                arg.text = std::move(*s);
                return arg;
            }
        } else if (c == '/') {
            if (auto r = regex_lit()) {
                return std::move(*r);
            }
        } else if (c == '[') {
            const std::size_t save = pos_;
            ++pos_;
            Arg list;
            list.kind = ArgKind::Strings;
            bool good = true;
            while (!eat(']')) {
                auto s = string_lit();
                if (!s.has_value()) {
                    good = false;
                    break;
                }
                list.list.push_back(std::move(*s));
                if (!eat(',') && peek() != ']') {
                    good = false;
                    break;
                }
            }
            if (good) {
                return list;
            }
            pos_ = save;
        } else if (c == '{') {
            ++pos_;
            arg.kind = ArgKind::Object;
            while (!eat('}')) {
                auto key = ident();
                if (!key.has_value()) {
                    key = string_lit();
                }
                if (!key.has_value() || !eat(':')) {
                    break;
                }
                if (*key == "message" && (peek() == '"' || peek() == '\'')) {
                    if (auto s = string_lit()) {
                        arg.text = std::move(*s);
                    }
                } else {
                    skip_value();
                }
                if (!eat(',') && peek() != '}') {
                    break;
                }
            }
            return arg;
        } else if (auto n = number_lit()) {
            arg.kind = ArgKind::Number;
            arg.number = *n;
            return arg;
        } else if (auto word = ident()) {
            if (*word == "true" || *word == "false") {
                arg.kind = ArgKind::Bool;
                arg.boolean = *word == "true";
                return arg;
            }
            pos_ -= word->size();
        }
        skip_value();
        return arg;
    }
    // Parses '(' args ')'; false on a missing paren.
    bool parse_args(std::vector<Arg>& out) {
        if (!eat('(')) {
            return false;
        }
        while (!eat(')')) {
            if (at_end()) {
                return false;
            }
            out.push_back(parse_arg());
            if (!eat(',') && peek() != ')') {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] std::size_t pos() const {
        return pos_;
    }
    void set_pos(std::size_t pos) {
        pos_ = pos;
    }

private:
    std::string_view text_;
    std::size_t pos_ = 0;
};

} // namespace tessera::ui::forms::detail

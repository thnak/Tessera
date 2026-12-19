// SPDX-License-Identifier: MIT

// `@supports` condition parser (split from supports.cpp): a bounded recursive-descent grammar over
// `not`, `and`, `or`, parenthesised groups, declarations and `selector()`.

#include "tessera/detail/text_util.hpp"
#include "tessera/ui/style/properties/supports.hpp"

#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::ui::style {

using tessera::detail::lower;
namespace {

std::string trim(std::string_view value) {
    return std::string(tessera::detail::trim(value));
}

bool is_word_char(unsigned char c) {
    return std::isalnum(c) != 0 || c == '-' || c == '_';
}

// `selector(<selector list>)`: the argument of a `@supports` selector query, or an empty view when
// `content` is not exactly that form.
std::string_view selector_argument(std::string_view content) {
    constexpr std::string_view kKeyword = "selector(";
    std::size_t end = content.size();
    while (end > 0 && std::isspace(static_cast<unsigned char>(content[end - 1])) != 0) {
        --end;
    }
    const std::string_view text = content.substr(0, end);
    if (text.size() <= kKeyword.size() || text.back() != ')') {
        return {};
    }
    for (std::size_t i = 0; i < kKeyword.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(text[i])) != kKeyword[i]) {
            return {};
        }
    }
    return text.substr(kKeyword.size(), text.size() - kKeyword.size() - 1);
}

// The nesting budget for a `@supports` condition, matching the at-rule, selector and var() bounds
// in spirit: a stylesheet must not be able to abort the compiler by nesting conditions. Both ways
// this grammar nests are counted by the same counter, because both build the same tree -- a
// parenthesised group (`( ( ... ) )`, which recurses through a nested parser) and a run of `not`
// (which recurses through `parse_unary`). Exceeding it is a diagnostic, not a crash.
//
// The number matters for one reason beyond taste: this parser runs on the compiled stylesheet of
// the NATIVE app, so a stylesheet from an untrusted source reaches it on the build side, not only
// in the design-time preview. #410 bounded the at-rule and selector recursion; this grammar is the
// one it left open, and a 40 KB file of nested `(` crashed `tessera_codegen` with a stack overflow
// (0xC00000FD) until this bound existed.
inline constexpr int kMaxSupportsDepth = 32;

class SupportsParser {
public:
    explicit SupportsParser(std::string_view text, int depth = 0)
        : text_(text),
          depth_(depth) {}

    SupportsParseResult parse() {
        SupportsParseResult result;
        // A nested parser is a nested parenthesised group, so its own depth is the entry point of
        // that recursion. Refusing here is what makes `((((...))))` a failed condition instead of a
        // stack overflow: the group is dropped with a diagnostic like any other bad condition.
        if (depth_ >= kMaxSupportsDepth) {
            result.ok = false;
            result.error_offset = position_;
            return result;
        }
        result.condition = parse_or();
        skip_space();
        if (!ok_ || position_ != text_.size()) {
            result.ok = false;
            result.error_offset = position_;
        }
        return result;
    }

private:
    void skip_space() {
        while (position_ < text_.size() &&
               std::isspace(static_cast<unsigned char>(text_[position_])) != 0) {
            ++position_;
        }
    }

    bool consume_word(std::string_view word) {
        skip_space();
        if (position_ + word.size() > text_.size()) {
            return false;
        }
        for (std::size_t i = 0; i < word.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(text_[position_ + i])) != word[i]) {
                return false;
            }
        }
        const std::size_t end = position_ + word.size();
        if (end < text_.size() && is_word_char(static_cast<unsigned char>(text_[end])) != 0) {
            return false;
        }
        position_ = end;
        return true;
    }

    // The index of the `(` of a `selector(` function at the current position, or npos.
    std::size_t selector_function_open() const {
        constexpr std::string_view kKeyword = "selector";
        if (position_ + kKeyword.size() >= text_.size()) {
            return std::string_view::npos;
        }
        for (std::size_t i = 0; i < kKeyword.size(); ++i) {
            if (std::tolower(static_cast<unsigned char>(text_[position_ + i])) != kKeyword[i]) {
                return std::string_view::npos;
            }
        }
        const std::size_t open = position_ + kKeyword.size();
        return text_[open] == '(' ? open : std::string_view::npos;
    }

    std::size_t matching_paren(std::size_t open) const {
        int depth = 0;
        char quote = 0;
        for (std::size_t i = open; i < text_.size(); ++i) {
            const char c = text_[i];
            if (quote != 0) {
                if (c == '\\' && i + 1 < text_.size()) {
                    ++i;
                } else if (c == quote) {
                    quote = 0;
                }
            } else if (c == '"' || c == '\'') {
                quote = c;
            } else if (c == '(') {
                ++depth;
            } else if (c == ')') {
                --depth;
                if (depth == 0) {
                    return i;
                }
            }
        }
        return std::string_view::npos;
    }

    std::size_t top_level_colon(std::string_view text) const {
        int depth = 0;
        char quote = 0;
        for (std::size_t i = 0; i < text.size(); ++i) {
            const char c = text[i];
            if (quote != 0) {
                if (c == '\\' && i + 1 < text.size()) {
                    ++i;
                } else if (c == quote) {
                    quote = 0;
                }
            } else if (c == '"' || c == '\'') {
                quote = c;
            } else if (c == '(') {
                ++depth;
            } else if (c == ')') {
                --depth;
            } else if (c == ':' && depth == 0) {
                return i;
            }
        }
        return std::string_view::npos;
    }

    SupportsCondition parse_or() {
        std::vector<SupportsCondition> children;
        children.push_back(parse_and());
        while (consume_word("or")) {
            children.push_back(parse_and());
        }
        if (children.size() == 1) {
            return std::move(children.front());
        }
        SupportsCondition condition;
        condition.kind = SupportsKind::Or;
        condition.children = std::move(children);
        return condition;
    }

    SupportsCondition parse_and() {
        std::vector<SupportsCondition> children;
        children.push_back(parse_unary());
        while (consume_word("and")) {
            children.push_back(parse_unary());
        }
        if (children.size() == 1) {
            return std::move(children.front());
        }
        SupportsCondition condition;
        condition.kind = SupportsKind::And;
        condition.children = std::move(children);
        return condition;
    }

    SupportsCondition parse_unary() {
        skip_space();
        if (consume_word("not")) {
            // `not` recurses through parse_unary, so a run of them is a nesting level like a
            // parenthesised group: count it and refuse rather than recurse off the stack.
            if (depth_ + 1 >= kMaxSupportsDepth) {
                ok_ = false;
                return {};
            }
            ++depth_;
            SupportsCondition condition;
            condition.kind = SupportsKind::Not;
            condition.children.push_back(parse_unary());
            --depth_;
            return condition;
        }
        return parse_primary();
    }

    SupportsCondition parse_primary() {
        skip_space();
        // `selector(<selector list>)` is a bare function form: CSS writes `@supports selector(...)`
        // without a wrapping parenthesis (stylesheet-v1 section 6.4).
        const std::size_t selector_open = selector_function_open();
        if (selector_open != std::string_view::npos) {
            const std::size_t close = matching_paren(selector_open);
            if (close == std::string_view::npos) {
                ok_ = false;
                return {};
            }
            SupportsCondition condition;
            condition.kind = SupportsKind::Selector;
            condition.selector = trim(text_.substr(selector_open + 1, close - selector_open - 1));
            position_ = close + 1;
            if (condition.selector.empty()) {
                ok_ = false;
            }
            return condition;
        }
        if (position_ >= text_.size() || text_[position_] != '(') {
            ok_ = false;
            return {};
        }
        const std::size_t close = matching_paren(position_);
        if (close == std::string_view::npos) {
            ok_ = false;
            return {};
        }

        const std::string_view content = text_.substr(position_ + 1, close - position_ - 1);
        position_ = close + 1;
        // `selector(<selector list>)` has no top-level colon and is not a nested condition: it asks
        // the selector engine whether it implements the selector (stylesheet-v1 section 6.4). This
        // is how a stylesheet gates its `::part()` rules on support.
        if (const std::string_view inner = selector_argument(content); !inner.empty()) {
            SupportsCondition condition;
            condition.kind = SupportsKind::Selector;
            condition.selector = trim(inner);
            if (condition.selector.empty()) {
                ok_ = false;
            }
            return condition;
        }
        const std::size_t colon = top_level_colon(content);
        if (colon != std::string_view::npos) {
            SupportsCondition condition;
            condition.kind = SupportsKind::Declaration;
            condition.property = trim(content.substr(0, colon));
            condition.value = trim(content.substr(colon + 1));
            if (condition.property.empty() || condition.value.empty()) {
                ok_ = false;
            }
            return condition;
        }

        SupportsParser nested(content, depth_ + 1);
        SupportsParseResult parsed = nested.parse();
        if (!parsed.ok) {
            ok_ = false;
            return {};
        }
        return std::move(parsed.condition);
    }

    std::string_view text_;
    std::size_t position_ = 0;
    bool ok_ = true;
    // How many `@supports` groups enclose this parser (see kMaxSupportsDepth).
    int depth_ = 0;
};

} // namespace

SupportsParseResult parse_supports_condition(std::string_view text) {
    SupportsParser parser(text);
    return parser.parse();
}

} // namespace tessera::ui::style

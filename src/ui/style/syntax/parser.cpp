// SPDX-License-Identifier: MIT

#include "tessera/ui/style/syntax/parser.hpp"
#include "tessera/ui/style/syntax/tokenizer.hpp"

#include <algorithm>
#include <cctype>
#include <utility>

namespace tessera::ui::style {
namespace {

bool is_trivia(TokenType type) {
    return type == TokenType::Whitespace || type == TokenType::Comment;
}

void append_text(std::string& output, const Token& token) {
    if (token.type == TokenType::Comment) {
        if (!output.empty() && output.back() != ' ') {
            output.push_back(' ');
        }
        return;
    }
    output.append(token.text.data(), token.text.size());
}

std::string trim(std::string value) {
    const auto first = std::find_if_not(value.begin(), value.end(),
                                        [](unsigned char c) { return std::isspace(c) != 0; });
    const auto last = std::find_if_not(value.rbegin(), value.rend(), [](unsigned char c) {
                          return std::isspace(c) != 0;
                      }).base();
    if (first >= last) {
        return {};
    }
    return std::string(first, last);
}

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return value;
}

bool strip_important(std::string& value) {
    const std::string trimmed = trim(value);
    const std::string lowered = lower(trimmed);
    constexpr std::string_view kImportant = "important";
    if (lowered.size() < kImportant.size() ||
        lowered.compare(lowered.size() - kImportant.size(), kImportant.size(), kImportant) != 0) {
        return false;
    }

    const std::size_t important_start = lowered.size() - kImportant.size();
    const std::size_t bang = lowered.rfind('!', important_start);
    if (bang == std::string::npos) {
        return false;
    }
    for (std::size_t i = bang + 1; i < important_start; ++i) {
        if (std::isspace(static_cast<unsigned char>(lowered[i])) == 0) {
            return false;
        }
    }

    const std::size_t original_bang = trimmed.rfind('!');
    if (original_bang == std::string::npos) {
        return false;
    }
    value = trim(trimmed.substr(0, original_bang));
    return true;
}

class Parser {
public:
    explicit Parser(std::vector<Token> tokens)
        : tokens_(std::move(tokens)) {}

    StyleSheet parse() {
        StyleSheet sheet;
        while (!at_end()) {
            skip_trivia();
            if (at_end()) {
                break;
            }
            if (peek().type == TokenType::AtKeyword) {
                sheet.at_rules.push_back(parse_at_rule());
            } else if (peek().type == TokenType::RightBrace ||
                       peek().type == TokenType::Semicolon) {
                take();
            } else {
                Rule rule = parse_rule();
                if (!rule.selector.empty()) {
                    sheet.rules.push_back(std::move(rule));
                }
            }
        }
        sheet.nested = std::move(nested_);
        return sheet;
    }

private:
    [[nodiscard]] bool at_end() const {
        return index_ >= tokens_.size() || tokens_[index_].type == TokenType::Eof;
    }
    [[nodiscard]] const Token& peek() const {
        return tokens_[index_];
    }
    Token take() {
        return tokens_[index_++];
    }
    void skip_trivia() {
        while (!at_end() && is_trivia(peek().type)) {
            ++index_;
        }
    }

    AtRule parse_at_rule() {
        const Token at = take();
        AtRule rule;
        rule.name = std::string(at.value);
        rule.offset = at.offset;

        int depth = 0;
        while (!at_end()) {
            const Token token = peek();
            if (depth == 0 &&
                (token.type == TokenType::LeftBrace || token.type == TokenType::Semicolon)) {
                break;
            }
            take();
            if (token.type == TokenType::Function || token.type == TokenType::LeftParen ||
                token.type == TokenType::LeftBracket) {
                ++depth;
            } else if (token.type == TokenType::RightParen ||
                       token.type == TokenType::RightBracket) {
                --depth;
            }
            append_text(rule.prelude, token);
        }
        rule.prelude = trim(rule.prelude);

        if (!at_end() && peek().type == TokenType::Semicolon) {
            take();
            return rule;
        }
        if (at_end() || peek().type != TokenType::LeftBrace) {
            return rule;
        }

        const Token brace = take();
        rule.has_block = true;
        rule.block_offset = brace.offset + brace.text.size();
        int braces = 1;
        while (!at_end()) {
            const Token token = take();
            if (token.type == TokenType::LeftBrace) {
                ++braces;
            } else if (token.type == TokenType::RightBrace) {
                --braces;
                if (braces == 0) {
                    break;
                }
            }
            // Verbatim, comments included: an offset into the block is then an offset into the
            // sheet once `block_offset` is added.
            rule.block.append(token.text.data(), token.text.size());
        }
        return rule;
    }

    Rule parse_rule() {
        Rule rule;
        rule.offset = peek().offset;

        int depth = 0;
        bool found_block = false;
        while (!at_end()) {
            const Token token = peek();
            if (depth == 0 && token.type == TokenType::LeftBrace) {
                take();
                found_block = true;
                break;
            }
            if (depth == 0 &&
                (token.type == TokenType::Semicolon || token.type == TokenType::RightBrace)) {
                break;
            }
            take();
            if (token.type == TokenType::Function || token.type == TokenType::LeftParen ||
                token.type == TokenType::LeftBracket) {
                ++depth;
            } else if (token.type == TokenType::RightParen ||
                       token.type == TokenType::RightBracket) {
                --depth;
            }
            append_text(rule.selector, token);
        }
        rule.selector = trim(rule.selector);

        if (!found_block) {
            return rule;
        }
        rule.declarations = parse_declarations();
        return rule;
    }

    std::vector<Declaration> parse_declarations() {
        std::vector<Declaration> declarations;
        while (!at_end()) {
            skip_trivia();
            if (at_end()) {
                break;
            }
            if (peek().type == TokenType::RightBrace) {
                take();
                break;
            }
            if (peek().type == TokenType::Semicolon) {
                take();
                continue;
            }
            if (peek().type == TokenType::AtKeyword) {
                nested_.push_back(peek().offset);
                skip_statement_or_block();
                continue;
            }
            if (at_nested_rule()) {
                nested_.push_back(peek().offset);
                skip_statement_or_block();
                continue;
            }
            if (peek().type != TokenType::Ident) {
                skip_to_declaration_end();
                continue;
            }

            Declaration declaration;
            declaration.offset = peek().offset;
            declaration.property = std::string(take().value);
            skip_trivia();
            if (at_end() || peek().type != TokenType::Colon) {
                skip_to_declaration_end();
                continue;
            }
            take();
            declaration.value = collect_value();
            declaration.important = strip_important(declaration.value);
            if (!declaration.value.empty()) {
                declarations.push_back(std::move(declaration));
            }
        }
        return declarations;
    }

    // A `{` before the next `;` or `}` outside parentheses means a nested style rule, not a
    // declaration. Only a custom property may hold braces in its value.
    [[nodiscard]] bool at_nested_rule() const {
        if (peek().type == TokenType::Ident && peek().value.starts_with("--")) {
            return false;
        }
        int depth = 0;
        for (std::size_t i = index_; i < tokens_.size(); ++i) {
            const TokenType type = tokens_[i].type;
            if (type == TokenType::Function || type == TokenType::LeftParen ||
                type == TokenType::LeftBracket) {
                ++depth;
            } else if (type == TokenType::RightParen || type == TokenType::RightBracket) {
                --depth;
            } else if (depth == 0 && type == TokenType::LeftBrace) {
                return true;
            } else if (depth == 0 &&
                       (type == TokenType::Semicolon || type == TokenType::RightBrace)) {
                return false;
            }
        }
        return false;
    }

    std::string collect_value() {
        std::string value;
        int depth = 0;
        while (!at_end()) {
            const Token& token = peek();
            if (depth == 0 &&
                (token.type == TokenType::Semicolon || token.type == TokenType::RightBrace)) {
                break;
            }
            const Token current = take();
            if (current.type == TokenType::Function || current.type == TokenType::LeftParen ||
                current.type == TokenType::LeftBracket) {
                ++depth;
            } else if (current.type == TokenType::RightParen ||
                       current.type == TokenType::RightBracket) {
                --depth;
            }
            append_text(value, current);
        }
        return trim(value);
    }

    void skip_to_declaration_end() {
        int depth = 0;
        while (!at_end()) {
            const Token token = peek();
            if (depth == 0 &&
                (token.type == TokenType::Semicolon || token.type == TokenType::RightBrace)) {
                return;
            }
            take();
            if (token.type == TokenType::Function || token.type == TokenType::LeftParen ||
                token.type == TokenType::LeftBracket || token.type == TokenType::LeftBrace) {
                ++depth;
            } else if (token.type == TokenType::RightParen ||
                       token.type == TokenType::RightBracket ||
                       token.type == TokenType::RightBrace) {
                --depth;
            }
        }
    }

    // Consumes one `@statement;`, or a prelude and its whole `{...}` block. Parentheses in the
    // prelude
    // (`@media (hover: hover)`, `&:not(.a)`) do not end it. A `}` before the block is the end of
    // the enclosing rule and is left there.
    void skip_statement_or_block() {
        int parentheses = 0;
        int braces = 0;
        while (!at_end()) {
            const TokenType type = peek().type;
            if (braces == 0 && parentheses == 0 && type == TokenType::RightBrace) {
                return;
            }
            take();
            if (type == TokenType::Function || type == TokenType::LeftParen ||
                type == TokenType::LeftBracket) {
                ++parentheses;
            } else if (type == TokenType::RightParen || type == TokenType::RightBracket) {
                --parentheses;
            } else if (type == TokenType::LeftBrace) {
                ++braces;
            } else if (type == TokenType::RightBrace && --braces == 0) {
                return;
            } else if (type == TokenType::Semicolon && braces == 0 && parentheses == 0) {
                return;
            }
        }
    }

    std::vector<Token> tokens_;
    std::size_t index_ = 0;
    std::vector<std::size_t> nested_;
};

} // namespace

StyleSheet parse_stylesheet(std::string_view source) {
    Tokenizer tokenizer(source);
    Parser parser(tokenizer.tokenize());
    return parser.parse();
}

StyleSheet parse_at_rule_block(const AtRule& at_rule) {
    StyleSheet sheet = parse_stylesheet(at_rule.block);
    const std::size_t base = at_rule.block_offset;
    for (Rule& rule : sheet.rules) {
        rule.offset += base;
        for (Declaration& declaration : rule.declarations) {
            declaration.offset += base;
        }
    }
    for (AtRule& nested : sheet.at_rules) {
        nested.offset += base;
        nested.block_offset += base;
    }
    for (std::size_t& offset : sheet.nested) {
        offset += base;
    }
    return sheet;
}

} // namespace tessera::ui::style

// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/regex_nodes.hpp"

#include <cstddef>
#include <cstdint>
#include <string_view>

// Issue #1884: recursive-descent parser for the bounded regular-expression subset. It fills a
// `regex_detail::Program`'s node and class tables without allocating; nesting, node count and
// class count are the named caps of regex_nodes.hpp. Grammar and syntax notes: regex_ops.hpp.
namespace tessera::ui::regex_detail {

class Parser {
public:
    [[nodiscard]] bool parse(std::string_view pattern, Program& out) {
        pattern_ = pattern;
        program_ = &out;
        pos_ = 0;
        depth_ = 0;
        error_ = false;
        out.clear();
        if (pattern.size() > kRegexMaxPattern) {
            return false;
        }
        out.root = parse_alt();
        return !error_ && pos_ == pattern_.size() && out.root < out.node_count;
    }

private:
    [[nodiscard]] bool at_end() const {
        return pos_ >= pattern_.size();
    }
    [[nodiscard]] char peek() const {
        return at_end() ? '\0' : pattern_[pos_];
    }
    char take() {
        return at_end() ? '\0' : pattern_[pos_++];
    }

    std::uint16_t add_node(NodeKind kind) {
        if (error_ || program_->node_count >= kRegexMaxNodes) {
            error_ = true;
            return 0;
        }
        const std::uint16_t index = static_cast<std::uint16_t>(program_->node_count++);
        program_->nodes[index] = Node{};
        program_->nodes[index].kind = kind;
        return index;
    }

    std::uint8_t add_class(const CharSet& set) {
        if (error_ || program_->class_count >= kRegexMaxClasses) {
            error_ = true;
            return 0;
        }
        program_->classes[program_->class_count] = set;
        return static_cast<std::uint8_t>(program_->class_count++);
    }

    std::uint16_t parse_alt() {
        if (depth_ >= kRegexMaxDepth) {
            error_ = true;
            return 0;
        }
        ++depth_;
        std::uint16_t result = parse_seq();
        while (!error_ && !at_end() && peek() == '|') {
            take();
            const std::uint16_t right = parse_seq();
            const std::uint16_t node = add_node(NodeKind::Alt);
            if (!error_) {
                program_->nodes[node].left = result;
                program_->nodes[node].right = right;
                result = node;
            }
        }
        --depth_;
        return result;
    }

    std::uint16_t parse_seq() {
        std::uint16_t result = add_node(NodeKind::Empty);
        while (!error_ && !at_end() && peek() != '|' && peek() != ')') {
            const std::uint16_t piece = parse_piece();
            if (error_) {
                return 0;
            }
            const std::uint16_t node = add_node(NodeKind::Seq);
            if (!error_) {
                program_->nodes[node].left = result;
                program_->nodes[node].right = piece;
                result = node;
            }
        }
        return result;
    }

    bool parse_number(std::uint16_t& out) {
        if (at_end() || peek() < '0' || peek() > '9') {
            return false;
        }
        std::uint32_t value = 0;
        while (!at_end() && peek() >= '0' && peek() <= '9') {
            value = value * 10 + static_cast<std::uint32_t>(take() - '0');
            if (value > kRegexMaxRepeat) {
                error_ = true;
                return false;
            }
        }
        out = static_cast<std::uint16_t>(value);
        return true;
    }

    bool parse_brace_quantifier(std::uint16_t& min, std::uint16_t& max) {
        take(); // `{`
        if (!parse_number(min)) {
            error_ = true;
            return false;
        }
        if (!at_end() && peek() == '}') {
            take();
            max = min;
            return true;
        }
        if (at_end() || peek() != ',') {
            error_ = true;
            return false;
        }
        take();
        if (!at_end() && peek() == '}') {
            take();
            max = kUnbounded;
            return true;
        }
        if (!parse_number(max) || max < min || at_end() || peek() != '}') {
            error_ = true;
            return false;
        }
        take();
        return true;
    }

    std::uint16_t parse_piece() {
        const std::uint16_t atom = parse_atom();
        if (error_) {
            return 0;
        }
        std::uint16_t min = 1;
        std::uint16_t max = 1;
        bool quantified = false;
        if (!at_end()) {
            const char c = peek();
            if (c == '*') {
                take();
                min = 0;
                max = kUnbounded;
                quantified = true;
            } else if (c == '+') {
                take();
                min = 1;
                max = kUnbounded;
                quantified = true;
            } else if (c == '?') {
                take();
                min = 0;
                max = 1;
                quantified = true;
            } else if (c == '{') {
                if (!parse_brace_quantifier(min, max)) {
                    return 0;
                }
                quantified = true;
            }
        }
        if (!quantified) {
            return atom;
        }
        if (!at_end() && peek() == '?') {
            take(); // lazy marker: the same language for a boolean test
        }
        if (!at_end() && (peek() == '*' || peek() == '+' || peek() == '?' || peek() == '{')) {
            error_ = true;
            return 0;
        }
        const std::uint16_t repeat = add_node(NodeKind::Repeat);
        if (!error_) {
            program_->nodes[repeat].left = atom;
            program_->nodes[repeat].min = min;
            program_->nodes[repeat].max = max;
        }
        return repeat;
    }

    bool parse_hex2(unsigned char& out) {
        auto digit = [](char c) -> int {
            if (c >= '0' && c <= '9') {
                return c - '0';
            }
            if (c >= 'a' && c <= 'f') {
                return c - 'a' + 10;
            }
            if (c >= 'A' && c <= 'F') {
                return c - 'A' + 10;
            }
            return -1;
        };
        if (pos_ + 2 > pattern_.size()) {
            return false;
        }
        const int high = digit(pattern_[pos_]);
        const int low = digit(pattern_[pos_ + 1]);
        if (high < 0 || low < 0) {
            return false;
        }
        pos_ += 2;
        out = static_cast<unsigned char>(high * 16 + low);
        return true;
    }

    // Decodes one escape after the backslash has been consumed. A shorthand adds to `set` and sets
    // `is_class`; otherwise `byte` is the literal and `is_class` is cleared.
    bool decode_escape(CharSet& set, unsigned char& byte, bool& is_class) {
        if (at_end()) {
            error_ = true;
            return false;
        }
        const char c = take();
        is_class = false;
        if (c == 'd' || c == 'D' || c == 'w' || c == 'W' || c == 's' || c == 'S') {
            const bool negate = c == 'D' || c == 'W' || c == 'S';
            const char lower = negate ? static_cast<char>(c + ('a' - 'A')) : c;
            const CharSet inner = shorthand(lower, negate);
            for (std::size_t i = 0; i < set.bits.size(); ++i) {
                set.bits[i] |= inner.bits[i];
            }
            is_class = true;
            return true;
        }
        switch (c) {
        case 'n':
            byte = '\n';
            return true;
        case 'r':
            byte = '\r';
            return true;
        case 't':
            byte = '\t';
            return true;
        case 'f':
            byte = '\f';
            return true;
        case 'v':
            byte = '\v';
            return true;
        case '0':
            byte = 0;
            return true;
        case 'x':
            if (!parse_hex2(byte)) {
                error_ = true;
                return false;
            }
            return true;
        default:
            break;
        }
        if ((c >= '1' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')) {
            error_ = true; // backreferences, \b, Unicode groups and properties are not V1
            return false;
        }
        byte = static_cast<unsigned char>(c);
        return true;
    }

    std::uint16_t parse_class() {
        take(); // `[`
        bool negate = false;
        if (!at_end() && peek() == '^') {
            take();
            negate = true;
        }
        CharSet set;
        bool closed = false;
        while (!error_ && !at_end()) {
            if (peek() == ']') {
                take();
                closed = true;
                break;
            }
            const char first = take();
            unsigned char from = 0;
            bool from_class = false;
            if (first == '\\') {
                if (!decode_escape(set, from, from_class)) {
                    return 0;
                }
            } else {
                from = static_cast<unsigned char>(first);
            }
            if (from_class) {
                continue;
            }
            if (!at_end() && peek() == '-' && pos_ + 1 < pattern_.size() &&
                pattern_[pos_ + 1] != ']') {
                take(); // `-`
                const char second = take();
                unsigned char to = 0;
                bool to_class = false;
                if (second == '\\') {
                    if (!decode_escape(set, to, to_class)) {
                        return 0;
                    }
                } else {
                    to = static_cast<unsigned char>(second);
                }
                if (to_class || to < from) {
                    error_ = true;
                    return 0;
                }
                set.add_range(from, to);
            } else {
                set.set(from);
            }
        }
        if (!closed) {
            error_ = true;
            return 0;
        }
        if (negate) {
            set.invert();
        }
        const std::uint16_t node = add_node(NodeKind::Class);
        if (!error_) {
            program_->nodes[node].cls = add_class(set);
        }
        return node;
    }

    std::uint16_t parse_atom() {
        if (at_end()) {
            error_ = true;
            return 0;
        }
        const char c = peek();
        switch (c) {
        case '^':
            take();
            return add_node(NodeKind::AssertStart);
        case '$':
            take();
            return add_node(NodeKind::AssertEnd);
        case '.':
            take();
            return add_node(NodeKind::Any);
        case '[':
            return parse_class();
        case '(': {
            take();
            if (!at_end() && peek() == '?') {
                take();
                if (at_end() || take() != ':') {
                    error_ = true;
                    return 0;
                }
            }
            const std::uint16_t inner = parse_alt();
            if (error_ || at_end() || take() != ')') {
                error_ = true;
                return 0;
            }
            return inner;
        }
        case '*':
        case '+':
        case '?':
        case '{':
        case '|':
        case ')':
            error_ = true;
            return 0;
        case '\\': {
            take();
            CharSet set;
            unsigned char byte = 0;
            bool is_class = false;
            if (!decode_escape(set, byte, is_class)) {
                return 0;
            }
            if (is_class) {
                const std::uint16_t node = add_node(NodeKind::Class);
                if (!error_) {
                    program_->nodes[node].cls = add_class(set);
                }
                return node;
            }
            const std::uint16_t node = add_node(NodeKind::Char);
            if (!error_) {
                program_->nodes[node].ch = byte;
            }
            return node;
        }
        default:
            break;
        }
        take();
        const std::uint16_t node = add_node(NodeKind::Char);
        if (!error_) {
            program_->nodes[node].ch = static_cast<std::uint8_t>(c);
        }
        return node;
    }

    std::string_view pattern_{};
    Program* program_ = nullptr;
    std::size_t pos_ = 0;
    std::size_t depth_ = 0;
    bool error_ = false;
};

} // namespace tessera::ui::regex_detail

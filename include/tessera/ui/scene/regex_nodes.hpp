// SPDX-License-Identifier: MIT

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

// Issue #1884: fixed-capacity data shared by the regex parser, emitter and matcher
// (`tessera/ui/scene/regex_ops.hpp`). No heap allocation and named caps keep a hostile pattern
// bounded across every layer. Supported syntax and semantics are documented in regex_ops.hpp.
namespace tessera::ui {

inline constexpr std::size_t kRegexMaxPattern = 256;
inline constexpr std::size_t kRegexMaxNodes = 512;
inline constexpr std::size_t kRegexMaxInstructions = 1024;
inline constexpr std::size_t kRegexMaxClasses = 64;
inline constexpr std::size_t kRegexMaxDepth = 32;
inline constexpr std::size_t kRegexMaxRepeat = 64;
inline constexpr std::size_t kRegexMaxSteps = 1U << 20U;

namespace regex_detail {

struct CharSet {
    std::array<std::uint64_t, 4> bits{};

    void set(unsigned char byte) {
        bits[byte / 64] |= std::uint64_t{1} << (byte % 64);
    }
    void add_range(unsigned char from, unsigned char to) {
        for (unsigned int value = from; value <= to; ++value) {
            set(static_cast<unsigned char>(value));
        }
    }
    void invert() {
        for (std::uint64_t& word : bits) {
            word = ~word;
        }
    }
    [[nodiscard]] bool contains(unsigned char byte) const {
        return (bits[byte / 64] & (std::uint64_t{1} << (byte % 64))) != 0;
    }
};

inline CharSet shorthand(char code, bool negate) {
    CharSet set;
    switch (code) {
    case 'd':
        set.add_range('0', '9');
        break;
    case 'w':
        set.add_range('a', 'z');
        set.add_range('A', 'Z');
        set.add_range('0', '9');
        set.set('_');
        break;
    case 's':
        for (const unsigned char c : {' ', '\t', '\n', '\r', '\f', '\v'}) {
            set.set(c);
        }
        break;
    default:
        break;
    }
    if (negate) {
        set.invert();
    }
    return set;
}

enum class NodeKind : std::uint8_t {
    Empty,
    Char,
    Any,
    Class,
    AssertStart,
    AssertEnd,
    Seq,
    Alt,
    Repeat,
};

struct Node {
    NodeKind kind = NodeKind::Empty;
    std::uint16_t left = 0;
    std::uint16_t right = 0;
    std::uint16_t min = 1;
    std::uint16_t max = 1; // kUnbounded when the quantifier has no upper bound
    std::uint8_t ch = 0;
    std::uint8_t cls = 0;
};

inline constexpr std::uint16_t kUnbounded = 0xFFFF;

enum class Op : std::uint8_t {
    Char,
    Any,
    Class,
    AssertStart,
    AssertEnd,
    Split,
    Jump,
    Match,
};

struct Inst {
    Op op = Op::Match;
    std::uint8_t ch = 0;
    std::uint8_t cls = 0;
    std::uint16_t x = 0xFFFF;
    std::uint16_t y = 0xFFFF;
};

// The result of parsing and emitting one pattern: instruction 0 is always `Match`, so
// `contains(0)` is the accept test during simulation.
struct Program {
    std::array<Node, kRegexMaxNodes> nodes{};
    std::array<CharSet, kRegexMaxClasses> classes{};
    std::array<Inst, kRegexMaxInstructions> inst{};
    std::size_t node_count = 0;
    std::size_t class_count = 0;
    std::size_t inst_count = 0;
    std::uint16_t root = 0;
    std::uint16_t start = 0;

    [[nodiscard]] std::uint16_t instruction_count() const {
        return static_cast<std::uint16_t>(inst_count);
    }
    [[nodiscard]] const Inst& instruction(std::uint16_t index) const {
        return inst[index];
    }
    [[nodiscard]] const CharSet& class_set(std::uint8_t index) const {
        return classes[index];
    }
    void clear() {
        node_count = 0;
        class_count = 0;
        inst_count = 1; // instruction 0 is Match
        inst[0] = Inst{Op::Match, 0, 0, 0xFFFF, 0xFFFF};
        root = 0;
        start = 0;
    }
};

} // namespace regex_detail
} // namespace tessera::ui

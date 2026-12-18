// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/scene/regex_parser.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>

// Issue #1884: bounded regular-expression matching for the TSX `/pattern/.test(text)` expression.
// A fixed-capacity Thompson NFA (no heap allocation, no recursion on input) is shared by the IR
// evaluator and generated C++ through this header, so the two compute the same result.
//
// Syntax: literal bytes, `.` (any byte except CR/LF), `^`, `$`, character classes `[...]` with `^`
// negation, ranges and `\d \D \w \W \s \S`, the same shorthands outside classes, escaped
// punctuation, `(...)` / `(?:...)`, `|`, and quantifiers `* + ? {m} {m,} {m,n}` (a trailing lazy
// `?` is accepted; it changes greediness only, not whether a match exists). Flags, backreferences,
// lookaround, `\b` and Unicode properties are rejected by the validator; the lexer checks every
// literal, so an unsupported pattern is a compile diagnostic, never a silent non-match.
namespace tessera::ui {

namespace regex_detail {

// Emits the Thompson NFA for `node`, whose successful path continues at `next_pc`. Branch bodies
// are emitted before their Split instruction, so no forward patching is needed.
class Emitter {
public:
    explicit Emitter(Program& program)
        : program_(program) {}

    [[nodiscard]] bool emit() {
        // The parser already cleared and filled the node/class tables; only the instruction table
        // is rebuilt here.
        program_.inst_count = 1;
        program_.inst[0] = Inst{Op::Match, 0, 0, 0xFFFF, 0xFFFF};
        program_.start = emit_node(program_.root, 0);
        return !error_;
    }

private:
    std::uint16_t emit_inst(Inst inst) {
        if (error_ || program_.inst_count >= kRegexMaxInstructions) {
            error_ = true;
            return 0;
        }
        const std::uint16_t index = static_cast<std::uint16_t>(program_.inst_count++);
        program_.inst[index] = inst;
        return index;
    }

    std::uint16_t emit_node(std::uint16_t index, std::uint16_t next_pc) {
        if (error_) {
            return next_pc;
        }
        const Node node = program_.nodes[index];
        switch (node.kind) {
        case NodeKind::Empty:
            return next_pc;
        case NodeKind::Char: {
            Inst inst{};
            inst.op = Op::Char;
            inst.ch = node.ch;
            inst.x = next_pc;
            return emit_inst(inst);
        }
        case NodeKind::Any: {
            Inst inst{};
            inst.op = Op::Any;
            inst.x = next_pc;
            return emit_inst(inst);
        }
        case NodeKind::Class: {
            Inst inst{};
            inst.op = Op::Class;
            inst.cls = node.cls;
            inst.x = next_pc;
            return emit_inst(inst);
        }
        case NodeKind::AssertStart:
        case NodeKind::AssertEnd: {
            Inst inst{};
            inst.op = node.kind == NodeKind::AssertStart ? Op::AssertStart : Op::AssertEnd;
            inst.x = next_pc;
            return emit_inst(inst);
        }
        case NodeKind::Seq: {
            const std::uint16_t right = emit_node(node.right, next_pc);
            return emit_node(node.left, right);
        }
        case NodeKind::Alt: {
            const std::uint16_t left = emit_node(node.left, next_pc);
            const std::uint16_t right = emit_node(node.right, next_pc);
            Inst inst{};
            inst.op = Op::Split;
            inst.x = left;
            inst.y = right;
            return emit_inst(inst);
        }
        case NodeKind::Repeat: {
            const std::uint16_t min = node.min;
            const bool unbounded = node.max == kUnbounded;
            const std::uint16_t max = node.max;
            if (min > kRegexMaxRepeat || (!unbounded && max > kRegexMaxRepeat)) {
                error_ = true;
                return next_pc;
            }
            if (min == 0 && unbounded) {
                const std::uint16_t split = emit_inst(Inst{Op::Split, 0, 0, 0xFFFF, next_pc});
                const std::uint16_t body = emit_node(node.left, split);
                if (!error_) {
                    program_.inst[split].x = body;
                }
                return split;
            }
            if (min == 1 && unbounded) {
                const std::uint16_t split = emit_inst(Inst{Op::Split, 0, 0, 0xFFFF, next_pc});
                const std::uint16_t body = emit_node(node.left, split);
                if (!error_) {
                    program_.inst[split].x = body;
                }
                return body;
            }
            std::uint16_t cont = next_pc;
            if (unbounded) {
                const std::uint16_t split = emit_inst(Inst{Op::Split, 0, 0, 0xFFFF, cont});
                const std::uint16_t body = emit_node(node.left, split);
                if (!error_) {
                    program_.inst[split].x = body;
                }
                cont = split;
            } else {
                for (std::uint16_t i = min; i < max && !error_; ++i) {
                    const std::uint16_t body = emit_node(node.left, cont);
                    cont = emit_inst(Inst{Op::Split, 0, 0, body, cont});
                }
            }
            for (std::uint16_t i = 0; i < min && !error_; ++i) {
                cont = emit_node(node.left, cont);
            }
            return cont;
        }
        }
        error_ = true;
        return next_pc;
    }

    Program& program_;
    bool error_ = false;
};

struct StateSet {
    std::array<std::uint64_t, (kRegexMaxInstructions + 63) / 64> bits{};

    [[nodiscard]] bool contains(std::uint16_t index) const {
        return (bits[index / 64] & (std::uint64_t{1} << (index % 64))) != 0;
    }
    bool set(std::uint16_t index) {
        const std::uint64_t mask = std::uint64_t{1} << (index % 64);
        if ((bits[index / 64] & mask) != 0) {
            return false;
        }
        bits[index / 64] |= mask;
        return true;
    }
    void clear() {
        bits.fill(0);
    }
};

// Parses and emits one pattern, or returns false when it is over a cap or unsupported.
[[nodiscard]] inline bool compile_regex(std::string_view pattern, Program& program) {
    Parser parser;
    return parser.parse(pattern, program) && Emitter(program).emit();
}

// Adds the epsilon/assertion closure of every set state at `at`; sequential pushes keep recursion
// out of the matcher and `set` rejects revisits so a cycle in the NFA terminates.
inline bool close_states(const Program& program, StateSet& set, std::size_t at,
                         std::size_t text_length, std::uint16_t* stack) {
    std::size_t top = 0;
    // Every state already in the set is queued once; an epsilon target is queued only the first
    // time `set` accepts it, so a cycle in the NFA terminates.
    for (std::uint16_t pc = 0; pc < program.instruction_count(); ++pc) {
        if (set.contains(pc)) {
            stack[top++] = pc;
        }
    }
    const auto push = [&](std::uint16_t target) -> bool {
        if (target == 0xFFFF || !set.set(target)) {
            return true;
        }
        if (top >= kRegexMaxInstructions) {
            return false;
        }
        stack[top++] = target;
        return true;
    };
    while (top != 0) {
        const Inst& inst = program.instruction(stack[--top]);
        if (inst.op == Op::Split) {
            if (!push(inst.y) || !push(inst.x)) {
                return false;
            }
        } else if (inst.op == Op::Jump) {
            if (!push(inst.x)) {
                return false;
            }
        } else if (inst.op == Op::AssertStart && at == 0) {
            if (!push(inst.x)) {
                return false;
            }
        } else if (inst.op == Op::AssertEnd && at == text_length) {
            if (!push(inst.x)) {
                return false;
            }
        }
    }
    return true;
}

} // namespace regex_detail

// True when `pattern` is valid in the supported subset. The TSX lexer calls this on every literal
// so an unsupported construct is a compile diagnostic, not a silent non-match.
[[nodiscard]] inline bool regex_valid(std::string_view pattern) {
    regex_detail::Program program;
    return regex_detail::compile_regex(pattern, program);
}

// `/pattern/.test(text)`: whether `pattern` matches anywhere in `text`. An invalid pattern (which
// a compiled literal has already been checked against) and a match that exhausts the named step
// cap return false.
[[nodiscard]] inline bool regex_test(std::string_view pattern, std::string_view text) {
    using namespace regex_detail;
    Program program;
    if (!compile_regex(pattern, program)) {
        return false;
    }
    StateSet current;
    StateSet next;
    std::array<std::uint16_t, kRegexMaxInstructions> stack{};
    const std::size_t text_length = text.size();
    std::size_t steps = 0;
    for (std::size_t at = 0; at <= text_length; ++at) {
        // A fresh attempt may begin at every position; AssertStart inside filters it to 0.
        current.set(program.start);
        if (!close_states(program, current, at, text_length, stack.data())) {
            return false;
        }
        if (current.contains(0)) { // instruction 0 is Match
            return true;
        }
        if (at == text_length) {
            return false;
        }
        next.clear();
        const unsigned char input = static_cast<unsigned char>(text[at]);
        for (std::uint16_t pc = 0; pc < program.instruction_count(); ++pc) {
            if (!current.contains(pc)) {
                continue;
            }
            if (++steps > kRegexMaxSteps) {
                return false;
            }
            const Inst& inst = program.instruction(pc);
            bool matched = false;
            switch (inst.op) {
            case Op::Char:
                matched = inst.ch == input;
                break;
            case Op::Any:
                matched = input != '\n' && input != '\r';
                break;
            case Op::Class:
                matched = program.class_set(inst.cls).contains(input);
                break;
            default:
                break;
            }
            if (matched && inst.x != 0xFFFF) {
                next.set(inst.x);
            }
        }
        current = next;
    }
    return false;
}

} // namespace tessera::ui

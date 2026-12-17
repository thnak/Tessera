// SPDX-License-Identifier: MIT

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace tessera::compiler::ir {

// The numeric type table of the TSX subset (#1887, owner decision 2026-12-16): the ISO C++ type
// names, never new Tessera names. One entry per accepted name; the name is also the IR type name,
// so a front end, the validator and codegen read one table instead of comparing strings.
// Multi-word names (`unsigned int`, `long long`) and `short`, `long`, `unsigned` are not accepted:
// the width of `long` differs between Windows and Linux, and generated output must not.
// `char`, `bool` and `wchar_t` are not numeric types here.

enum class NumericKind : std::uint8_t { Signed, Unsigned, Floating };

struct NumericType {
    std::string_view name; // the TSX spelling and the IR type name
    std::string_view
        cpp; // the C++ spelling in generated code (fixed width types are `std::`-qualified)
    NumericKind kind;
    std::uint8_t bits;
};

// Every accepted numeric type, in a fixed order: `int`, `float`, `double`, then `int8_t` to
// `int64_t` and `uint8_t` to `uint64_t`.
std::span<const NumericType> numeric_types();

// The entry for `name`, or nullopt when it is not an accepted numeric type spelling.
std::optional<NumericType> find_numeric_type(std::string_view name);

// True when `name` is an accepted numeric type spelling.
bool is_numeric_type(std::string_view name);

// The ISO spelling for a near miss (`uint32`, `u32`, `int64`, `i8`, `uint`, `unsigned`, `bigint`),
// or an empty view when `name` is not a recognisable numeric spelling. For a diagnostic's fix-it
// only.
std::string_view suggest_numeric_type(std::string_view name);

inline bool is_integral(const NumericType& type) {
    return type.kind != NumericKind::Floating;
}

// True for `float` and `double`: the two floating spellings. Until `float` becomes 32 bit (#1887
// slice 3b) both are IEEE binary64 in the evaluator and `double` in generated C++, so a rule
// written for "a floating IR type" holds for both. Prefer this to comparing with `"float"`.
inline bool is_floating_type(std::string_view name) {
    return name == "float" || name == "double";
}

// True when the integer literal `value` is representable in `type`: a range check for an integer
// type (as C++ narrowing in a braced initializer would be), and always true for a floating type,
// which takes an integer literal exactly up to its mantissa and is converted by the C++ compiler.
bool integer_literal_fits(const NumericType& type, std::int64_t value);

} // namespace tessera::compiler::ir

// SPDX-License-Identifier: MIT

#include "tessera/compiler/ir/numeric_types.hpp"

#include <array>

namespace tessera::compiler::ir {
namespace {

// `float` is listed as the ISO 32-bit type. Until the migration slice lands, generated code still
// maps the TSX `float` to a C++ `double`; that mapping stays in codegen, not in this table.
constexpr std::array<NumericType, 11> kNumericTypes{{
    {"int", "int", NumericKind::Signed, 32},
    {"float", "float", NumericKind::Floating, 32},
    {"double", "double", NumericKind::Floating, 64},
    {"int8_t", "std::int8_t", NumericKind::Signed, 8},
    {"int16_t", "std::int16_t", NumericKind::Signed, 16},
    {"int32_t", "std::int32_t", NumericKind::Signed, 32},
    {"int64_t", "std::int64_t", NumericKind::Signed, 64},
    {"uint8_t", "std::uint8_t", NumericKind::Unsigned, 8},
    {"uint16_t", "std::uint16_t", NumericKind::Unsigned, 16},
    {"uint32_t", "std::uint32_t", NumericKind::Unsigned, 32},
    {"uint64_t", "std::uint64_t", NumericKind::Unsigned, 64},
}};

} // namespace

std::span<const NumericType> numeric_types() {
    return kNumericTypes;
}

std::optional<NumericType> find_numeric_type(std::string_view name) {
    for (const NumericType& type : kNumericTypes) {
        if (type.name == name) {
            return type;
        }
    }
    return std::nullopt;
}

bool is_numeric_type(std::string_view name) {
    return find_numeric_type(name).has_value();
}

std::string_view suggest_numeric_type(std::string_view name) {
    if (name == "uint" || name == "unsigned") {
        return "uint32_t";
    }
    if (name == "bigint") {
        return "int64_t";
    }
    // `u32`, `i8`, `uint16`, `int64`: a sign prefix, a width, no `_t`.
    std::string_view digits = name;
    bool is_unsigned = false;
    if (digits.starts_with("uint")) {
        digits.remove_prefix(4);
        is_unsigned = true;
    } else if (digits.starts_with("int")) {
        digits.remove_prefix(3);
    } else if (digits.starts_with("u")) {
        digits.remove_prefix(1);
        is_unsigned = true;
    } else if (digits.starts_with("i")) {
        digits.remove_prefix(1);
    } else {
        return {};
    }
    if (digits == "8") {
        return is_unsigned ? "uint8_t" : "int8_t";
    }
    if (digits == "16") {
        return is_unsigned ? "uint16_t" : "int16_t";
    }
    if (digits == "32") {
        return is_unsigned ? "uint32_t" : "int32_t";
    }
    if (digits == "64") {
        return is_unsigned ? "uint64_t" : "int64_t";
    }
    return {};
}

bool integer_literal_fits(const NumericType& type, std::int64_t value) {
    switch (type.kind) {
    case NumericKind::Floating:
        return true;
    case NumericKind::Signed: {
        if (type.bits >= 64) {
            return true;
        }
        const std::int64_t limit = std::int64_t{1} << (type.bits - 1);
        return value >= -limit && value < limit;
    }
    case NumericKind::Unsigned: {
        if (value < 0) {
            return false;
        }
        return type.bits >= 64 || value < (std::int64_t{1} << type.bits);
    }
    }
    return false;
}

} // namespace tessera::compiler::ir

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

std::span<const NumericType> numeric_types() { return kNumericTypes; }

std::optional<NumericType> find_numeric_type(std::string_view name) {
    for (const NumericType& type : kNumericTypes) {
        if (type.name == name) {
            return type;
        }
    }
    return std::nullopt;
}

bool is_numeric_type(std::string_view name) { return find_numeric_type(name).has_value(); }

} // namespace tessera::compiler::ir

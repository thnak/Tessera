// SPDX-License-Identifier: MIT

#pragma once

#include "other_formats.hpp"

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The tessera.json document model shared by the printer (json_format.cpp) and the strict JSON
// parser (json_parse.cpp). Scalars keep their raw text so the printer never rewrites a string or a
// number.
namespace tessera::compiler::format {

// One object member: the key's raw text (quotes included) and its value. A named struct, not
// `std::pair<std::string, Value>`: libstdc++ 15's `std::pair` needs a complete `Value` when the
// containing `std::vector` is instantiated (its trait probes are instantiated eagerly), so a pair
// used as a member of `Value` is rejected as an incomplete type. `std::vector<Member>` over a
// forward-declared `Member` is fine in C++17: vector only needs the complete type where it is used,
// so `Member` is completed after `Value` below. `key` comes before `value` so the printer reads a
// member in source order.
struct Member;

struct Value {
    enum class Kind : std::uint8_t { Scalar, Object, Array } kind = Kind::Scalar;
    std::string raw; // scalar text, or an object key's raw string
    std::vector<Member> members;
    std::vector<Value> items;
};

struct Member {
    std::string key;
    Value value;
};

// Parses strict JSON (no comments, no trailing commas). On failure `problem` says why and where.
bool parse_json_value(std::string_view source, Value& out, Problem& problem);

} // namespace tessera::compiler::format

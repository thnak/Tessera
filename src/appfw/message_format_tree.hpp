// SPDX-License-Identifier: MIT
//
// The parsed MessageFormat tree shared by the parser and the formatter (docs/design/
// message-format.md). Internal to `src/appfw`.

#pragma once

#include "message_format_locale.hpp"
#include "tessera/appfw/message_format.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace tessera::appfw::message_format_detail {

enum class NodeKind : std::uint8_t { Text, Argument, Number, Plural, Select, Pound, DateTime };

struct Branch;

struct Node {
    NodeKind kind = NodeKind::Text;
    std::string text; // Text: the literal; otherwise the argument name
    bool ordinal = false;
    double offset = 0.0;
    std::vector<Branch> branches;
    NumberStyle number;     // Number
    DateTimeStyle datetime; // DateTime
};

struct Branch {
    std::string selector;
    bool exact = false;
    double exact_value = 0.0;
    std::vector<Node> body;
};

} // namespace tessera::appfw::message_format_detail

namespace tessera::appfw {

struct ParsedMessage::Impl {
    std::vector<message_format_detail::Node> nodes;
};

} // namespace tessera::appfw

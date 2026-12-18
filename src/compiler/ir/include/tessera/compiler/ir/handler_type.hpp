// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/ir/numeric_types.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::ir {

// Issue #1612: the type of a static context that carries a declared handler or a record holding
// one. The IR spelling is `handler` for a parameterless handler and `handler<T1,T2,...>` for
// one with parameters. Only value types a generated handler parameter can spell are accepted.
struct HandlerTypeInfo {
    std::vector<std::string> params;
};

inline bool is_handler_param_type(std::string_view type) {
    return type == "bool" || type == "int" || type == "string" || is_floating_type(type);
}

inline std::optional<HandlerTypeInfo> parse_handler_type(std::string_view type) {
    if (type == "handler") {
        return HandlerTypeInfo{};
    }
    constexpr std::string_view kPrefix = "handler<";
    if (type.size() <= kPrefix.size() || type.rfind(kPrefix, 0) != 0 || type.back() != '>') {
        return std::nullopt;
    }
    const std::string_view inner(type.substr(kPrefix.size(), type.size() - kPrefix.size() - 1));
    if (inner.empty()) {
        return HandlerTypeInfo{};
    }
    HandlerTypeInfo info;
    std::size_t start = 0;
    while (start <= inner.size()) {
        const std::size_t comma = inner.find(',', start);
        const std::string_view piece = comma == std::string_view::npos
                                           ? inner.substr(start)
                                           : inner.substr(start, comma - start);
        if (piece.empty() || !is_handler_param_type(piece)) {
            return std::nullopt;
        }
        info.params.emplace_back(piece);
        if (comma == std::string_view::npos) {
            break;
        }
        start = comma + 1;
    }
    return info;
}

inline bool is_handler_type(std::string_view type) {
    return parse_handler_type(type).has_value();
}

inline std::string make_handler_type(const std::vector<std::string>& params) {
    if (params.empty()) {
        return "handler";
    }
    std::string out = "handler<";
    for (std::size_t i = 0; i < params.size(); ++i) {
        if (i != 0) {
            out += ',';
        }
        out += params[i];
    }
    out += '>';
    return out;
}

} // namespace tessera::compiler::ir

// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/ast.hpp"

#include <functional>
#include <optional>
#include <string>
#include <string_view>

// Issue #1884: JSX attribute spread `{...source}` over a statically known record. A component's
// props parameter, an object literal, or a reference with a declared record type (a prop, state,
// loop item or member chain) expands to one attribute per record member, so the lowering stays
// homogeneous: each expanded field goes through the same attribute path as if it were written.
namespace tessera::compiler::lowering::internal {

struct NodeState;

using SpreadFieldConsumer =
    std::function<bool(std::string_view name, const jsx::Expr& value, jsx::Span span)>;

// Expands the spread attribute's fields through `consume` in declaration order. Reports and
// returns false when the source has no statically known record shape or a field is malformed.
[[nodiscard]] bool expand_spread_fields(NodeState& state, const jsx::JsxAttribute& attribute,
                                        const SpreadFieldConsumer& consume);

// The declared IR type of a reference chain, including a typed loop local and a member walk
// through the module record table; empty when the chain has no known type.
[[nodiscard]] std::optional<std::string> declared_reference_type(const NodeState& state,
                                                                 std::string_view chain);

} // namespace tessera::compiler::lowering::internal

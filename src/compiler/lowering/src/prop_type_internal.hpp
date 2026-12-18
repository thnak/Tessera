// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/front_end_options.hpp"
#include "tessera/compiler/jsx/type_ast.hpp"

#include <optional>
#include <string>
#include <unordered_map>

// Internal seam of the declared prop record lowering: the written-type to IR-type mapping.
// Not installed; only src/compiler/lowering includes it.
namespace tessera::compiler::lowering::internal {

// Anonymous object types in a props type, keyed by their AST node, mapped to the record name the
// collection pass synthesized (issue #804).
using AnonymousRecords = std::unordered_map<const jsx::TypeNode*, std::string>;

// The written type -> IR v1 type mapping for one prop; `nullopt` means the V1 type list cannot
// represent it (the caller reports the prop and the source spelling, never drops it).
[[nodiscard]] std::optional<std::string> lower_prop_type(const jsx::TypeNode& type,
                                                         const AnonymousRecords* anonymous,
                                                         jsx::Tier tier = jsx::Tier::Compiled);

} // namespace tessera::compiler::lowering::internal

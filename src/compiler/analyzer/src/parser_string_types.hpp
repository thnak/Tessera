// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/module_ast.hpp"

#include <string>
#include <string_view>
#include <unordered_map>

// A named string type (`type Status = "idle" | "busy"`, `type Id = string`, a string `enum`) is
// replaced by what it names wherever a type is written, so no later pass meets the name. The IR
// has no alias form. Across files it travels as a value namespace, as an `enum` does (#1034).
namespace tessera::compiler::jsx {

using TypeAliases = std::unordered_map<std::string, ModuleItem*>;

// The string type `name` stands for (a literal union, or `string`) placed at `span`, from an alias
// of this file or an imported namespace. Null when `name` is something else.
[[nodiscard]] TypePtr string_type_of(std::string_view name, Span span, const TypeAliases& aliases,
                                     const NamespaceTable& imported);

// `S | "c"` with a substituted `S` is one literal union, not a union inside a union. A union with
// any other member is left as written.
void flatten_literal_union(TypeNode& type);

// Lists the exported string types of `module` in `Module::namespaces`, for the files that import
// them.
void export_string_types(Module& module, const NamespaceTable& imported);

} // namespace tessera::compiler::jsx

// SPDX-License-Identifier: MIT

#pragma once

// The free helpers of the parser's translation units, split from parser_internal.hpp by size.
#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/compiler/jsx/type_ast.hpp"

#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::jsx {

// True for a custom hook's name: `use` plus an uppercase letter (docs/specs/custom-hooks-v1.md
// section 2). `useState` and friends are core hooks, not declarations, so they are excluded by the
// uppercase rule only in the sense that a core hook is never declared in a project file.
[[nodiscard]] bool is_hook_declaration_name(std::string_view name);

// parser_number_hint.cpp (ADR-111 item 5): the `TESSERA_JSX_TYPE_NUMBER` fix-it for the type
// written next to `name` (a member, a state variable); empty `name` gives the neutral hint.
[[nodiscard]] std::string number_type_hint(std::string_view name);

// parser_type.cpp (issue #1884): built-in scalar type names that are never a string-literal
// union alias, used by the `Record`/`Map` key check here and in the module expansion.
[[nodiscard]] bool is_non_string_record_key(std::string_view name);

// parser_type_queries.cpp (issue #1884): whether a parsed type is a string-literal key union.
[[nodiscard]] bool is_string_literal_type(const TypeNode& type);

// parser_type_generics.cpp (issue #1884): clone `body` replacing each declared type parameter
// name with its matching argument. `budget` is decremented per substituted node; null when the
// declaration's arity does not match the application.
[[nodiscard]] TypePtr substitute_type_params(const TypeNode& body,
                                             const std::vector<TypeParam>& params,
                                             const std::vector<TypePtr>& args, Span call_span);

// parser_entries.cpp (issue #1533): whether `expr` is `Object.entries(<reference>)`.
[[nodiscard]] bool is_object_entries(const Expr& expr);
// `<reference>.entries()`, a map's own spelling of the same.
[[nodiscard]] bool is_entries_method(const Expr& expr);

// parser_handler_sugar.cpp (issue #1533): a name or a member chain, safe to read more than once.
[[nodiscard]] bool is_plain_reference(const Expr& expr);
// `xs.forEach((x) => ...)`: one plain parameter and a sync arrow.
[[nodiscard]] bool is_for_each_statement(const Expr& call);

// The locals of a `[key, value]` entry pattern; `value` is empty when only the key is bound.
struct EntryNames {
    std::string key;
    std::string value;
    Span key_span;
};

} // namespace tessera::compiler::jsx

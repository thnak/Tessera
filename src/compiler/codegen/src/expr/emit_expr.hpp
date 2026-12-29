// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {

[[nodiscard]] ExprEmission emit_expr(const ir::Expr& expr, const ir::Component& component,
                                     const LocalBindings& locals = {},
                                     std::span<const ir::RecordType> records = {});

// The conditional/optional/coalesce tail of `emit_expr`, split out at the size budget
// (`emit_expr_tail.cpp`). `emit_expr` dispatches here for those kinds only.
[[nodiscard]] ExprEmission emit_expr_tail(const ir::Expr& expr, const ir::Component& component,
                                          const LocalBindings& locals,
                                          std::span<const ir::RecordType> records);

// True when `expr` is a string in generated C++, for the `+` concatenation rule (issue #1250): a
// string literal, a template or catalog message, or a reference whose declared text family is
// `String`. Defined in `emit_expr_operand.cpp`.
[[nodiscard]] bool string_operand(const ir::Expr& expr, const ir::Component& component,
                                  const LocalBindings& locals);

// The equalities C++ cannot spell operand by operand: a key name, `e.target === e.currentTarget`
// and a nullable value against `null`. Nullopt for any other expression. Defined in
// `emit_expr_operand.cpp`.
[[nodiscard]] std::optional<ExprEmission>
emit_special_equality(const ir::Expr& expr, const ir::Component& component,
                      const LocalBindings& locals, std::span<const ir::RecordType> records);

// The error of a plain field read (`user.name`) on a nullable record. Defined in
// `emit_expr_operand.cpp`.
[[nodiscard]] std::string nullable_field_error(std::string_view id);

// `base` followed by the member path `fields` (`""` or `.a.b`), going through every optional that
// `present` marks (`ir::Expr::present`). Defined in `emit_present.cpp`, like the two below.
[[nodiscard]] std::string present_path(std::string_view base, std::string_view fields,
                                       std::uint32_t present);

// True when `expr` is a reference whose own nullable value a condition proves present, so its
// type is the inner one.
[[nodiscard]] bool leaf_present(const ir::Expr& expr);

// True when the path `fields` reads through an optional member that nothing proves present.
[[nodiscard]] bool member_needs_guard(std::string_view base_type, std::string_view fields,
                                      std::uint32_t present,
                                      std::span<const ir::RecordType> records);

// True when the emitted C++ of `expr` is a `const char*`: a string literal, or a conditional whose
// branches both are. Defined in `emit_expr_operand.cpp`.
[[nodiscard]] bool char_pointer_text(const ir::Expr& expr);

// `text`, the emitted C++ of `expr`, as the condition of an `if`: an equality loses its own
// parentheses, because `if ((a == b))` is an error under -Wparentheses-equality. Defined in
// `emit_expr_operand.cpp`.
[[nodiscard]] std::string condition_text(const ir::Expr& expr, std::string text);

// True when the component holds a mixed string `+` whose number operand formats through the
// per-file `format_value` helpers (issue #1745), so `needs_format` must emit them. Defined in
// `emit_mixed_concat.cpp`.
[[nodiscard]] bool component_mixed_concat(const ir::Component& component);

// The id (`obs::<name>`) of the component's locale-epoch observable (the `epoch_changed` member of
// `tessera::appfw::LocaleService`, bound by the i18n shim), or empty. A catalog message depends on
// it. Defined in emit_message.cpp.
[[nodiscard]] std::string locale_epoch_observable(const ir::Component& component);

// Emits an IR `message` (docs/design/message-format.md section 5) as one full-expression over the
// cached `LocaleService` pointer. Defined in emit_message.cpp.
[[nodiscard]] ExprEmission emit_message(const ir::Expr& expr, const ir::Component& component,
                                        const LocalBindings& locals,
                                        std::span<const ir::RecordType> records = {});

// Emits `[...a, x]` (ADR-111 item 3) over `tessera::ui::concat_list`. Defined in
// emit_list_concat.cpp.
[[nodiscard]] ExprEmission emit_list_concat(const ir::Expr& expr, const ir::Component& component,
                                            const LocalBindings& locals,
                                            std::span<const ir::RecordType> records);

// Emits `list[i]` (issue #1610, ADR-134) over `tessera::ui::list_at` (a zero fallback, no copy),
// `list_at_or` or `list_member_or`. Defined in emit_list_sort.cpp.
[[nodiscard]] ExprEmission emit_list_index(const ir::Expr& expr, const ir::Component& component,
                                           const LocalBindings& locals,
                                           std::span<const ir::RecordType> records);

// Emits `list.sort(...)` (issue #1625) over `tessera::ui::sorted_list`, `sort_by` or `sort_list`.
// Defined in emit_list_sort.cpp.
[[nodiscard]] ExprEmission emit_list_sort(const ir::Expr& expr, const ir::Component& component,
                                          const LocalBindings& locals,
                                          std::span<const ir::RecordType> records);

// Emits `list.map(item => <value>)` in a value position (issue #1533) over
// `tessera::ui::map_list` (or `map_list_indexed` when the arrow names an index). Defined in
// emit_list_sort.cpp.
[[nodiscard]] ExprEmission emit_list_map(const ir::Expr& expr, const ir::Component& component,
                                         const LocalBindings& locals,
                                         std::span<const ir::RecordType> records);

// Emits `list.reduce((acc, item) => <value>, init)` (issue #1533) over
// `tessera::ui::reduce_list`. Defined in emit_list_sort.cpp.
[[nodiscard]] ExprEmission emit_list_reduce(const ir::Expr& expr, const ir::Component& component,
                                            const LocalBindings& locals,
                                            std::span<const ir::RecordType> records);

// Emits an IR template: folded text when no part substitutes, else one immediately invoked lambda
// that appends each part with the formatting of the text bindings (#1222). Defined in
// emit_message.cpp.
[[nodiscard]] ExprEmission emit_template(const ir::Expr& expr, const ir::Component& component,
                                         const LocalBindings& locals,
                                         std::span<const ir::RecordType> records);

// Emits an initializer expression: a state/prop/animated initial value position, where an IR array
// literal becomes a braced C++ list (`std::vector<std::string> items_ = {"a", "b"};`). Everywhere
// else `emit_expr` reads one through `emit_array`.
// `records` (ADR-103) is the module's record table: a record value names the C++ type of an
// optional list member from it. Empty keeps every caller that has no table as it was.
[[nodiscard]] ExprEmission emit_initializer_expr(const ir::Expr& expr,
                                                 const ir::Component& component,
                                                 std::span<const ir::RecordType> records = {});

// An array read in an expression. A list of literals of one type (a module constant) is one
// `static const` vector; computed elements of one scalar type build a vector at each read.
[[nodiscard]] ExprEmission emit_array(const ir::Expr& expr, const ir::Component& component,
                                      const LocalBindings& locals,
                                      std::span<const ir::RecordType> records);

// `const auto& name` of a list lambda whose body is `body`, marked when the body does not read it.
[[nodiscard]] std::string list_item_param(const std::string& name, const std::string& body);

// ADR-111 item 4: `map<string,V>` calls (emit_map_ops.cpp). `is_map_call` is also true for an
// `includes` whose receiver is a map-typed state or prop.
[[nodiscard]] bool is_map_call(const ir::Expr& expr, const ir::Component& component);

[[nodiscard]] ExprEmission emit_map_call(const ir::Expr& expr, const ir::Component& component,
                                         const LocalBindings& locals,
                                         std::span<const ir::RecordType> records);

// `mapOf(k, v, ...)` as a braced `StringMap` initializer, for a position that knows its type.
[[nodiscard]] ExprEmission emit_map_initializer(const ir::Expr& expr,
                                                const ir::Component& component,
                                                const LocalBindings& locals,
                                                std::span<const ir::RecordType> records);

} // namespace tessera::compiler::codegen::internal

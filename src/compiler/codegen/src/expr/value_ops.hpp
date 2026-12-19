// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>

// Text value typing and the shared hash/append emission of the generated update path
// (docs/design/compiler.md section 11). Shared by apply_state()'s interpolated text and metadata
// and by the generated keyed-list item content pass, so both follow one formatting/hash contract.
namespace tessera::compiler::codegen::internal {

// The C++ type family a text interpolation expression produces.
enum class TextValueType : std::uint8_t { Bool, Int, Float, String };

// The text family of an IR type name, when it has a printable C++ form.
[[nodiscard]] std::optional<TextValueType> text_value_type(std::string_view ir_type);

// The declared text family of a component field reference (`state::x`, `prop::x`, `anim::x`).
// Local names are handled by infer_text_type; this covers the component scope only.
//
// `records` is the module's record type table and is what makes a dotted member read printable
// (#827): `state::state.count` names a record-typed cell, and the record itself has no printable
// form, so the lookup has to reach the *member's* declared type. An empty table keeps the old
// behaviour, which is why every existing caller compiles unchanged.
[[nodiscard]] std::optional<TextValueType>
declared_text_type(const ir::Component& component, std::span<const ir::RecordType> records,
                   std::string_view id);

// The declared IR type of a component field reference (`state::x`, `prop::x`, `anim::x`), or an
// empty view when `id` names no declared cell (`text_type_declared.cpp`). A dotted id is *not*
// resolved here: the caller splits it first, because the base has to be looked up and the rest
// walked through the record table. Shared by the declared-type walks, which split it out further.
[[nodiscard]] std::string_view declared_ir_type(const ir::Component& component,
                                                std::string_view id);

// The declared type of record member `name` in the module table, or an empty view
// (`text_type_declared.cpp`).
[[nodiscard]] std::string_view record_member_type(std::span<const ir::RecordType> records,
                                                  std::string_view type_name,
                                                  std::string_view name);

// The text family of a loop local or a dotted read into one (`value_ops.cpp`'s emission half);
// `value_expr_type.cpp`'s inference reads it for a `Ref` in a mapped element or fold position.
[[nodiscard]] std::optional<TextValueType> local_text_type(const LocalBindings& locals,
                                                           std::string_view id,
                                                           std::span<const ir::RecordType> records);

// Static type inference for a text interpolation expression. `locals` supplies the loop item/index
// of a generated list-item builder; it is empty outside a template.
[[nodiscard]] std::optional<TextValueType> infer_text_type(const ir::Expr& expr,
                                                           const ir::Component& component,
                                                           std::span<const ir::RecordType> records,
                                                           const LocalBindings& locals = {});

// The element IR type of a list expression (a list ref, a loop local, or a filter/slice/sort of
// one), or empty when it is not statically known. Issue #1610: a filter predicate's and a sort
// key's item are typed with it, so `rows.filter((r) => r.label !== "")` reads a record member.
[[nodiscard]] std::string list_element_ir_type(const ir::Expr& list, const ir::Component& component,
                                               std::span<const ir::RecordType> records,
                                               const LocalBindings& locals = {});

// The declared IR type of an expression as far as codegen can tell without a type pass (a ref, a
// list operation's list, an index read's element, a mapped element expression, a literal), or
// empty when unknown. Issue #1533: a reduce's accumulator is typed with it, so `acc` reads a
// record member the same way a filter item does.
[[nodiscard]] std::string expr_ir_type_string(const ir::Expr& expr, const ir::Component& component,
                                              std::span<const ir::RecordType> records,
                                              const LocalBindings& locals = {});

// The owning declared-IR-type walk (`value_expr_type.cpp`, split out of `value_ops.cpp` at the
// 500-line limit in issue #1533): a mapped list's built `list<elem>` type, which only an owning
// result can carry. `expr_ir_type_string` is its public face; `value_ops.cpp`'s emission and
// `emit_dynamic_plan_util.cpp` read it through that, and the text-family fallback here types a
// mapped element expression whose shape names no declared type.
[[nodiscard]] std::string expr_ir_type_owned(const ir::Expr& expr, const ir::Component& component,
                                             std::span<const ir::RecordType> records,
                                             const LocalBindings& locals = {});

// Static type inference over one expression (the anonymous-namespace walk in
// `value_expr_type.cpp`): the text family an interpolation position produces. `emit_value_ops`
// (`value_ops.cpp`) reads it for its hash/append typing; `infer_text_type` is the public face.
[[nodiscard]] std::optional<TextValueType> infer_type(const ir::Expr& expr,
                                                      const ir::Component& component,
                                                      std::span<const ir::RecordType> records,
                                                      const LocalBindings& locals = {});

// True when `expr` has a printable text form (interpolation or scalar formatting).
[[nodiscard]] bool printable_text_expression(const ir::Expr& expr, const ir::Component& component,
                                             std::span<const ir::RecordType> records,
                                             const LocalBindings& locals = {});
// Emits the value ops for one text expression. `hash_var` non-empty accumulates a value hash
// without allocation (the change-detection pass); empty with `append_target` non-empty appends
// formatted text to that string (the rebuild pass). Exactly one mode is active.
[[nodiscard]] bool emit_value_ops(CppWriter& writer, const ir::Expr& expr,
                                  const ir::Component& component,
                                  std::span<const ir::RecordType> records,
                                  const LocalBindings& locals, const std::string& hash_var,
                                  const std::string& append_target, std::string& error);

} // namespace tessera::compiler::codegen::internal

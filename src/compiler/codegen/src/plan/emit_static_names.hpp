// SPDX-License-Identifier: MIT

#pragma once

#include "core/codegen_internal.hpp"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// Build-time names of a component (ADR-086, ADR-120): the literal `className` lists and `id`
// symbols its build() writes, as constants, plus the constexpr tables that let the process registry
// resolve them (include/tessera/foundation/value/static_names.hpp).
namespace tessera::compiler::codegen::internal {

struct StaticNames {
    // Literal class attribute values and `part` lists, spelled as written, sorted and unique.
    std::vector<std::string> class_lists;
    // Literal element ids, sorted and unique.
    std::vector<std::string> ids;
    // Literal alias tags (`tag`), sorted and unique.
    std::vector<std::string> tags;
    // Component instance hosts' component names, sorted and unique.
    std::vector<std::string> components;
    // Literal roles that are not canonical `AriaRole` spellings (`progressbar`, `navigation`),
    // emitted as `kSymbol<"...">` constants, sorted and unique.
    std::vector<std::string> roles;

    [[nodiscard]] bool empty() const {
        return class_lists.empty() && ids.empty() && tags.empty() && components.empty() &&
               roles.empty();
    }
};

// The literal `className`, `part`, `id` and `tag` values of the element nodes of `component` that
// the emitter writes as constants, plus the component names its instance hosts set. The same rule
// decides both sides: `static_class_text`, `static_id_text`.
[[nodiscard]] StaticNames collect_static_names(const ir::IrModule& module,
                                               const ir::Component& component);

// True when `text` is written as a build-time handle: non-blank and within the node's metadata cap
// (a longer value is truncated by the string setter, so it keeps the string path and its result).
[[nodiscard]] bool static_class_text(std::string_view text);
[[nodiscard]] bool static_id_text(std::string_view text);

// A class expression whose every value is known at build time: a literal, a ternary of literals, or
// a template of literal text and such ternaries (at most four choices, so at most 16 values).
// `closed_class_values` lists the values; `closed_class_choice` is the C++ expression of type
// `ClassList` that picks among their constants, or nullopt for an open expression (a
// service string, a prop). An error from emitting a test goes to `error`.
[[nodiscard]] std::optional<std::vector<std::string>> closed_class_values(const ir::Expr& expr);
[[nodiscard]] std::optional<std::string>
closed_class_choice(const ir::Expr& expr, const ir::Component& component, std::string& error);

// The C++ expressions generated code writes: `tessera::ui::style::kClassList<"a b">`.
[[nodiscard]] std::string static_class_expr(std::string_view text);
[[nodiscard]] std::string static_symbol_expr(std::string_view text);

// The 31-bit content hashes of static_names.hpp, repeated here because codegen reads the IR only
// and links no engine code; a unit test pins them against the engine's constexpr functions.
[[nodiscard]] std::uint32_t static_symbol_hash(std::string_view name);
[[nodiscard]] std::uint32_t static_class_hash(std::string_view text);

// The first collision among the names of every component of `module` (two different names with one
// id), as a diagnostic, or empty. The registry would refuse the second install at run time; the
// generator says so at build time instead.
[[nodiscard]] std::string static_name_collision(const ir::IrModule& module);

// Writes the namespace block (constants, tokens, tables and the installing variable) for a
// component with `names`, at global scope before the component's namespace opens.
// Collects the component's names itself and writes nothing when it has none.
void emit_static_names_block(CppWriter& writer, const ir::IrModule& module,
                             const ir::Component& component);

} // namespace tessera::compiler::codegen::internal

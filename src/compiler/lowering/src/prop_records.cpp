// SPDX-License-Identifier: MIT

// Slice 4: a component's declared prop records. The props parameter's type is either an inline
// object type or a type alias; the alias may be declared in another project file and reached
// through `import type`/`import`, an `as` rename or a re-export chain (issue #70). Every member
// becomes one `ir::Prop` in declaration order (docs/specs/ir-v1.md section 2), so where the alias
// is authored cannot change the records. A destructuring default (`{ label = "" }`) becomes the
// record's `default_value`; value-record types and callback *binding* stay documented gaps
// (docs/design/jsx-ir-lowering.md section 9).

#include "hook_lowering_internal.hpp"
#include "node_lowering_internal.hpp"
#include "prop_type_internal.hpp"
#include "record_internal.hpp"
#include "tessera/compiler/ir/numeric_types.hpp"
#include "tessera/compiler/jsx/parser.hpp"
#include "tessera/compiler/lowering/type_alias.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_set>
#include <utility>
#include <vector>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::size_t kMaxAliasDepth = 8;

// The default forms of jsx-subset-v1.md section 6: a literal, or a flat list of literals. A
// computed default would need a runtime, and the IR has no expression form for a list of lists.
bool is_literal_default(const jsx::Expr& expr) {
    switch (expr.kind) {
    case jsx::ExprKind::Number:
    case jsx::ExprKind::String:
    case jsx::ExprKind::Boolean:
    case jsx::ExprKind::Null:
        return true;
    case jsx::ExprKind::Array:
        for (const jsx::ExprPtr& element : expr.operands) {
            if (!element || element->kind == jsx::ExprKind::Array ||
                !is_literal_default(*element)) {
                return false;
            }
        }
        return true;
    default:
        return false;
    }
}

const jsx::PropBinding* find_binding(const NodeState& state, std::string_view name) {
    for (const jsx::PropBinding& binding : state.context.component.props_bindings) {
        if (binding.name == name) {
            return &binding;
        }
    }
    return nullptr;
}

const jsx::ModuleItem* find_alias(const jsx::Module& module, std::string_view name) {
    for (const jsx::ModuleItem& item : module.items) {
        if (item.kind == jsx::ItemKind::TypeAlias && item.name == name) {
            return &item;
        }
    }
    return nullptr;
}

// The object body of the props type, and the file its member spans belong to.
struct MembersView {
    const std::vector<jsx::TypeMember>* members = nullptr;
    std::string_view file;
};

// Reports a type-resolution error. The span may live in another project file; `TypeNameTable`
// carries that file's source map so the diagnostic keeps the right line and column, and the message
// names the foreign file because `jsx::Diagnostic` has no file field.
void fail_type(NodeState& state, std::string_view code, std::string message, std::string_view file,
               jsx::Span span, std::string_view suggestion = {}) {
    if (state.error) {
        return;
    }
    const jsx::SourceMap* map = &state.context.source_map;
    if (file != state.context.file) {
        if (state.context.types != nullptr) {
            if (const jsx::SourceMap* foreign = state.context.types->map_of(file)) {
                map = foreign;
            }
        }
        message += " (in `" + std::string(file) + "`)";
    }
    state.error = jsx::Diagnostic{code,
                                  jsx::Severity::Error,
                                  std::move(message),
                                  map->resolve(span),
                                  std::string(suggestion),
                                  std::nullopt,
                                  std::string(file)};
}

// A prop declared as a string literal or a union of them: its IR type is `string`, so this is the
// only record that its set of values is closed (#960).
bool is_string_literal_set(const jsx::TypeNode& type) {
    if (type.kind == jsx::TypeKind::StringLiteral) {
        return true;
    }
    if (type.kind != jsx::TypeKind::Union || type.children.empty()) {
        return false;
    }
    for (const jsx::TypePtr& child : type.children) {
        if (!child || child->kind != jsx::TypeKind::StringLiteral) {
            return false;
        }
    }
    return true;
}

enum class MembersKind : std::uint8_t { None, Found, Error };
// The declared members of the props type, or `None` when the component declares no props parameter
// or its type is not an object. With a `TypeNameTable` the name is resolved across project files,
// following imports, `as` renames and re-export chains to the one declaration that owns the object
// body (issue #70); a name declared as a component/constant, a missing name inside an imported
// alias and a cycle are loud. Without a table only a same-file alias chain is followed, and a name
// with no declaration keeps the pre-slice-4 behavior (the documented gap for entry points that
// lower a single component).
MembersKind props_members(NodeState& state, MembersView& view) {
    const jsx::ModuleItem& component = state.context.component;
    if (!component.has_props || !component.props_type) {
        return MembersKind::None;
    }
    const jsx::TypeNode* type = component.props_type.get();
    std::string_view scope = state.context.file;
    std::unordered_set<const jsx::ModuleItem*> visited;
    for (std::size_t depth = 0; depth < kMaxAliasDepth; ++depth) {
        if (type->kind == jsx::TypeKind::Object) {
            view = MembersView{&type->members, scope};
            return MembersKind::Found;
        }
        if (type->kind != jsx::TypeKind::Name || !type->children.empty()) {
            return MembersKind::None; // a union/function/generic props type has no prop records
        }
        if (state.context.types != nullptr) {
            const TypeNameEntry* entry = state.context.types->find(scope, type->text);
            if (entry == nullptr) {
                if (scope == state.context.file) {
                    return MembersKind::None;
                }
                fail_type(state, "TESSERA_IR_TYPE_UNRESOLVED",
                          "type `" + type->text + "` is not declared in `" + std::string(scope) +
                              "`",
                          scope, type->span);
                return MembersKind::Error;
            }
            if (entry->kind == TypeNameKind::Value) {
                fail_type(state, "TESSERA_IR_TYPE_NOT_ALIAS",
                          "`" + type->text + "` is declared in `" + std::string(scope) +
                              "` as a component or constant, not as a type alias",
                          scope, type->span, "declare the props type with `type`");
                return MembersKind::Error;
            }
            if (entry->alias == nullptr || !entry->alias->type) {
                fail_type(state, "TESSERA_IR_MALFORMED",
                          "type alias `" + type->text + "` has no target type", entry->alias_file,
                          type->span);
                return MembersKind::Error;
            }
            if (!visited.insert(entry->alias).second) {
                fail_type(state, "TESSERA_IR_TYPE_CYCLE",
                          "type-alias cycle through `" + type->text + "`", entry->alias_file,
                          type->span, "break the alias chain");
                return MembersKind::Error;
            }
            type = entry->alias->type.get();
            scope = entry->alias_file;
            continue;
        }
        if (state.context.module == nullptr) {
            return MembersKind::None;
        }
        const jsx::ModuleItem* alias = find_alias(*state.context.module, type->text);
        if (alias == nullptr || !alias->type) {
            return MembersKind::None;
        }
        if (!visited.insert(alias).second) {
            fail_type(state, "TESSERA_IR_TYPE_CYCLE",
                      "type-alias cycle through `" + type->text + "`", scope, type->span,
                      "break the alias chain");
            return MembersKind::Error;
        }
        type = alias->type.get();
    }
    fail_type(state, "TESSERA_IR_UNSUPPORTED",
              "the props type alias chain is deeper than " + std::to_string(kMaxAliasDepth) +
                  " aliases",
              scope, type->span);
    return MembersKind::Error;
}
} // namespace
DeclaredPropsKind lower_declared_props(NodeState& state, std::vector<ir::Prop>& props,
                                       std::vector<std::string>* enum_like) {
    MembersView view;
    const MembersKind kind = props_members(state, view);
    if (kind == MembersKind::None) {
        return DeclaredPropsKind::None;
    }
    if (kind == MembersKind::Error) {
        return DeclaredPropsKind::Error;
    }
    const std::vector<jsx::TypeMember>& members = *view.members;
    std::unordered_set<std::string> names;
    for (const jsx::TypeMember& member : members) {
        if (member.name.empty() || !member.type) {
            fail_type(state, "TESSERA_IR_MALFORMED",
                      "a declared prop record needs a name and a type", view.file, member.span);
            return DeclaredPropsKind::Error;
        }
        if (!names.insert(member.name).second) {
            fail_type(state, "TESSERA_IR_DUPLICATE_ID", "duplicate prop `" + member.name + "`",
                      view.file, member.span);
            return DeclaredPropsKind::Error;
        }
        std::optional<std::string> type =
            lower_prop_type(*member.type, state.context.anonymous_records, state.context.tier);
        if (!type) {
            fail_type(state, "TESSERA_IR_UNSUPPORTED",
                      "prop `" + member.name + "` has a type with no IR form in v1 (`" +
                          jsx::dump(*member.type) + "`)",
                      view.file, member.type->span,
                      "write an IR type, for example `string`, `int`, `T[]`, `optional<...>` or "
                      "a payload record name");
            return DeclaredPropsKind::Error;
        }
        if (enum_like != nullptr && *type == "string" && is_string_literal_set(*member.type)) {
            enum_like->push_back(member.name);
        }
        if (member.name == "children") {
            // Section 3.4: the slot has the `children` type, no default and no `?`. The React
            // spelling `children?: ReactNode` is the same slot, and a slot is optional by nature
            // (ADR-131 decision 1).
            const bool react_spelling = *type == "element";
            if ((member.optional && !react_spelling) || (*type != "children" && !react_spelling)) {
                fail_type(state, "TESSERA_IR_SLOT",
                          "the `children` prop declares the static slot, so it has type "
                          "`Children` and no `?`",
                          view.file, member.span);
                return DeclaredPropsKind::Error;
            }
            if (const jsx::PropBinding* binding = find_binding(state, member.name);
                binding != nullptr && binding->default_value) {
                fail_node(state, "TESSERA_IR_SLOT", "the `children` prop has no default value",
                          binding->span);
                return DeclaredPropsKind::Error;
            }
            props.push_back(ir::Prop{"children", "children", nullptr});
            continue;
        }
        if (*type == "children") {
            fail_type(state, "TESSERA_IR_SLOT",
                      "prop `" + member.name + "` cannot have the `children` slot type", view.file,
                      member.span);
            return DeclaredPropsKind::Error;
        }
        // ADR-131: a named (`element`) or indexed (`list<element>`) slot. `ReactNode | null` is the
        // same slot, because an absent slot is already empty; a slot takes no default.
        if (*type == "element" || *type == "list<element>" || *type == "optional<element>") {
            if (const jsx::PropBinding* binding = find_binding(state, member.name);
                binding != nullptr && binding->default_value) {
                fail_node(state, "TESSERA_IR_SLOT",
                          "prop `" + member.name + "` is a slot, so it has no default value",
                          binding->span);
                return DeclaredPropsKind::Error;
            }
            const std::string slot_type = *type == "list<element>" ? *type : "element";
            props.push_back(ir::Prop{member.name, slot_type, nullptr, true});
            continue;
        }
        // The destructuring on the props parameter is where a default is authored; the alias only
        // carries `?`. Lowering keeps both records: `optional` is the "may be omitted" flag and
        // `default_value` is the value codegen initializes the prop field with.
        ir::ExprPtr default_value;
        if (const jsx::PropBinding* binding = find_binding(state, member.name);
            binding != nullptr && binding->default_value) {
            // ADR-051 slice 3: a prop whose declared type names a module record takes an object
            // literal default (`{ padding = { top: 4 } }`), which lowers to an `ir::Record`
            // (docs/specs/ir-v1.md sections 4.3 and 8.5). Every other type keeps the literal rule
            // of jsx-subset-v1.md section 6, because a record is the only object-literal position.
            const ir::RecordType* record = nullptr;
            if (state.context.records != nullptr) {
                if (const std::optional<std::string_view> name =
                        record_name_of(*state.context.records, *type)) {
                    record = find_record(*state.context.records, *name);
                }
            }
            if (record != nullptr) {
                if (binding->default_value->kind != jsx::ExprKind::Object) {
                    fail_node(state, "TESSERA_IR_RECORD_VALUE",
                              "the default of prop `" + member.name + "` is type `" + record->name +
                                  "`, so it must be an object literal",
                              binding->span);
                    return DeclaredPropsKind::Error;
                }
                RecordLoweringState record_state{state.context.source_map, state.context.file,
                                                 std::nullopt};
                default_value = lower_record_value(record_state, *binding->default_value, *record,
                                                   *state.context.records);
                if (!default_value) {
                    if (!state.error && record_state.error) {
                        state.error = std::move(record_state.error);
                    }
                    return DeclaredPropsKind::Error;
                }
            } else {
                if (!is_literal_default(*binding->default_value)) {
                    // An object literal here means the prop's type names no record of this module:
                    // either it is not a record at all, or the entry point lowered a single
                    // component and has no module type table (ADR-051 slice 3).
                    fail_node(state, "TESSERA_IR_UNSUPPORTED",
                              binding->default_value->kind == jsx::ExprKind::Object
                                  ? "an object literal default of prop `" + member.name +
                                        "` needs a declared record type; `" + *type +
                                        "` is not a record of this module"
                                  : "default of prop `" + member.name +
                                        "` must be a literal or a literal list",
                              binding->span);
                    return DeclaredPropsKind::Error;
                }
                default_value = lower_node_expression(state, *binding->default_value);
                if (!default_value) {
                    return DeclaredPropsKind::Error;
                }
            }
        }
        // An omittable record prop with no default is nullable (owner decision 2026-12-29): an
        // omitted prop is null, which a default record could not be told apart from.
        if (member.optional && !default_value && state.context.records != nullptr &&
            find_record(*state.context.records, *type) != nullptr) {
            *type = "optional<" + *type + ">";
        }
        props.push_back(ir::Prop{member.name, *type, std::move(default_value), member.optional});
    }
    // A default on a name the alias does not declare would silently disappear; reject it instead.
    for (const jsx::PropBinding& binding : state.context.component.props_bindings) {
        if (binding.default_value && names.find(binding.name) == names.end()) {
            fail_node(state, "TESSERA_IR_UNSUPPORTED",
                      "default of `" + binding.name + "` has no declared prop record",
                      binding.span);
            return DeclaredPropsKind::Error;
        }
    }
    return DeclaredPropsKind::Lowered;
}
} // namespace tessera::compiler::lowering::internal

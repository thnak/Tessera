// SPDX-License-Identifier: MIT

// ADR-051 slice 4: the generated C++ form of the IR record type table (docs/specs/ir-v1-expr.md
// sections 2.2 and 10). One aggregate `struct` per declared record, in the module's `types` order
// (sorted by name), in a per-module `<module>_types.hpp`.
//
// Placement: ADR-051 section 5 says "the generated header of the first component that uses it", but
// ADR-040 base mode makes a generated header include the *developer* `.hpp` of a component it
// references, never another component's `.g.hpp`. A struct placed in one component's header would
// therefore be invisible to a second using component (or redefined by it), so the structs live in
// this one per-module header instead, the same idiom as `<module>_stylesheets.hpp` and
// `<module>_theme.hpp`. The decision note in the ADR records the deviation.
//
// A record's members keep declaration order, which is the aggregate's designated-initialization
// order, so `Size{.w = 1, .h = 2}` is checked by the C++ compiler. A member that is another
// declared record is the struct's own type name; a `list<T>`/`optional<T>` member is the
// corresponding standard wrapper.
//
// Issue #834 (ADR-051 implementation note): every record also gets
//   - `bool operator==(const R&) const = default` (C++20, field-wise in declaration order,
//     recursive through nested records and `list`/`optional` members), which is what makes a record
//     setter equality-gated and a prop hash guard possible. Floats compare with IEEE `==`
//     (ADR-041 decision 6): a NaN field is never equal, so it always counts as changed.
//   - a field-wise FNV-1a `hash_value(const R&)` over the shared `tessera::ui::effect_hash`
//     helpers, used by the prop hash guards and the per-item content pass. It allocates nothing.

#include "context_handlers.hpp"
#include "emit_record_hash.hpp"
#include "emit_types_header.hpp"
#include "tessera/compiler/ir/handler_type.hpp"

#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::compiler::codegen::internal {
namespace {

// The generated C++ type of one record member. A record name is emitted verbatim (records live in
// the same header, and a by-value member only needs a complete type where the aggregate is used,
// not where it is declared). An `optional` member becomes `std::optional<T>`, which is why the IR
// keeps `optional` as a flag rather than baking it into the type name. Anything with no C++ form is
// a codegen error: the IR validator has already rejected the unsupported shapes.
std::optional<std::string> record_member_type(const ir::RecordMember& member,
                                              const ir::IrModule& module) {
    // `module.types` lets a `list<Record>` member (ADR-103, `series: { points: Point[] }`) name its
    // element record; the plain scalar and list forms map as before.
    if (const std::optional<std::string> mapped = cpp_type(member.type, module.types)) {
        return member.optional ? "std::optional<" + *mapped + ">" : mapped;
    }
    for (const ir::RecordType& record : module.types) {
        if (record.name == member.type) {
            return member.optional ? "std::optional<" + record.name + ">" : record.name;
        }
    }
    return std::nullopt;
}

// The records in declaration order: each after every record its members name by value, through any
// `list<>`/`optional<>` wrapper. Depth-first over `types` order, so a module whose names already
// sort in dependency order keeps its output, and the result is deterministic. The IR validator has
// already rejected a cycle; a hand-built one would still terminate because a record is marked
// before its members are visited.
void visit_record(const ir::IrModule& module, const ir::RecordType& record,
                  std::set<std::string_view>& seen, std::vector<const ir::RecordType*>& order) {
    if (!seen.insert(record.name).second) {
        return;
    }
    for (const ir::RecordMember& member : record.members) {
        if (const ir::RecordType* held =
                find_record_type(module, innermost_record_name(member.type))) {
            visit_record(module, *held, seen, order);
        }
    }
    order.push_back(&record);
}

std::vector<const ir::RecordType*> declaration_order(const ir::IrModule& module) {
    std::set<std::string_view> seen;
    std::vector<const ir::RecordType*> order;
    order.reserve(module.types.size());
    for (const ir::RecordType& record : module.types) {
        visit_record(module, record, seen, order);
    }
    return order;
}

} // namespace

const ir::RecordType* find_record_type(const ir::IrModule& module, std::string_view name) {
    for (const ir::RecordType& record : module.types) {
        if (record.name == name) {
            return &record;
        }
    }
    return nullptr;
}

namespace {

bool uses_vector_record_members(const ir::IrModule& module) {
    for (const ir::RecordType& record : module.types) {
        for (const ir::RecordMember& member : record.members) {
            const std::string_view inner = innermost_record_name(member.type);
            if (inner == "vec2" || inner == "vec3" || inner == "vec4") {
                return true;
            }
        }
    }
    return false;
}

} // namespace

bool emit_types_header(const ir::IrModule& module, GeneratedFile& file, std::string& error) {
    CppWriter writer;
    writer.line("// SPDX-License-Identifier: MIT");
    writer.line("// Generated by Tessera codegen from the IR (ADR-051 record types); see "
                "docs/specs/ir-v1-expr.md section 10.");
    writer.line("// Developer code belongs only inside [DEVELOPER_LOGIC_START/END] regions.");
    writer.line("#pragma once");
    writer.line("");
    writer.line("#include \"tessera/ui/scene/component_lifecycle.hpp\"");
    writer.line("");
    writer.line("#include <cstdint>");
    if (uses_vector_record_members(module)) {
        writer.line("#include <array>");
    }
    writer.line("#include <optional>");
    writer.line("#include <string>");
    writer.line("#include <vector>");
    writer.line("");
    writer.open("namespace " + module.name);
    writer.open("namespace gen");
    // The aggregate structs first, so the hash helpers below can name any record. A by-value member
    // (`Axis axis`, `std::optional<Axis>`) needs its type complete where it is declared, so the
    // structs follow dependency order (ADR-103): a record comes after every record it holds, and
    // `types` order (by name) breaks ties.
    for (const ir::RecordType* record_ptr : declaration_order(module)) {
        const ir::RecordType& record = *record_ptr;
        writer.line("// Record `" + record.name + "` (" + record.id + ").");
        writer.open("struct " + record.name);
        for (const ir::RecordMember& member : record.members) {
            if (ir::is_handler_type(member.type)) {
                continue;
            }
            const std::optional<std::string> type = record_member_type(member, module);
            if (!type) {
                error = "TESSERA_CODEGEN_UNSUPPORTED: member `" + member.name + "` of record `" +
                        record.name + "` has a type with no C++ form (`" + member.type + "`)";
                return false;
            }
            writer.line(*type + " " + member.name + " = {};");
        }
        // ADR-051 implementation note (#834): generated equality is what makes a record setter
        // equality-gated and a record a valid prop-hash/change-detection key. C++20's defaulted
        // `==` is field-wise in declaration order, recursive through nested records and the
        // `list`/`optional` members, and IEEE for a float field (NaN never equal: the safe
        // direction, ADR-041 decision 6).
        writer.line("bool operator==(const " + record.name + "&) const = default;");
        writer.close(";");
        writer.line("");
    }
    // Issue #1612: static context carriers for handler-valued contexts.
    if (!emit_context_handler_carriers(writer, module, error)) {
        return false;
    }
    // The field-wise hash, one overload per record, after every struct is complete so a nested
    // record's own `hash_value` is visible. A `list`/`optional` member recurses through the same
    // helpers; a scalar goes through `effect_hash`, which is the shared FNV-1a contract.
    //
    // Forward-declare every overload first: `types` is sorted by name, so a record may name a
    // nested record that is defined later. A record type holds an incomplete member only until the
    // aggregate is used, and a `hash_value` call is a use, so the declaration has to precede every
    // definition rather than following declaration order.
    for (const ir::RecordType& record : module.types) {
        writer.line("inline std::uint64_t hash_value(const " + record.name + "& value);");
    }
    if (!module.types.empty()) {
        writer.line("");
    }
    for (const ir::RecordType& record : module.types) {
        if (!emit_record_hash_definition(writer, record, module, error)) {
            return false;
        }
    }
    writer.close("");
    writer.close("");
    file.path = module.name + "_types.hpp";
    file.text = std::move(writer.text);
    return true;
}

bool uses_record_types(const ir::Component& component, const ir::IrModule& module) {
    if (module_has_context_handlers(module)) {
        // Handler contexts carry generated carrier structs in the same header.
        return true;
    }
    for (const ir::Prop& prop : component.props) {
        if (find_record_type(module, innermost_record_name(prop.type)) != nullptr) {
            return true;
        }
    }
    // A handler parameter can name a declared record (a custom-element manifest event payload,
    // issue #1432 slice 6): the generated handler signature needs the aggregate header.
    for (const ir::Handler& handler : component.handlers) {
        for (const ir::Param& param : handler.params) {
            if (find_record_type(module, innermost_record_name(param.type)) != nullptr) {
                return true;
            }
        }
    }
    for (const ir::State& state : component.state) {
        if (state.initial != nullptr) {
            if (find_record_type(module, innermost_record_name(state.type)) != nullptr) {
                return true;
            }
        }
    }
    // A `useObservable` of a record type names the aggregate in its cached pointer and accessor.
    for (const ir::Observable& observable : component.observables) {
        if (find_record_type(module, innermost_record_name(observable.type)) != nullptr) {
            return true;
        }
    }
    // A record-typed `useResource` data names the aggregate in its generated accessor (#1525).
    for (const ir::Resource& resource : component.resources) {
        if (find_record_type(module, innermost_record_name(resource.type)) != nullptr) {
            return true;
        }
    }
    // A `useContext` of a record type (ADR-066 item 5): the consumer's environment field is that
    // aggregate.
    for (const ir::Environment& env : component.environment) {
        if (env.provider.rfind("context:", 0) == 0 &&
            find_record_type(module, innermost_record_name(env.type)) != nullptr) {
            return true;
        }
    }
    return false;
}

std::string_view innermost_record_name(std::string_view ir_type) {
    for (const std::string_view wrapper : {"list<", "optional<"}) {
        if (ir_type.size() > wrapper.size() + 1 && ir_type.rfind(wrapper, 0) == 0 &&
            ir_type.back() == '>') {
            return innermost_record_name(
                ir_type.substr(wrapper.size(), ir_type.size() - wrapper.size() - 1));
        }
    }
    return ir_type;
}

} // namespace tessera::compiler::codegen::internal

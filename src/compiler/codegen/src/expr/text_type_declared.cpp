// SPDX-License-Identifier: MIT

// The declared text family of a component field reference (docs/design/compiler.md section 11).
// Split from `value_ops.cpp` when that file reached the 500-line hard limit (issue #1250): the
// subject here is resolving an id against the component's declared cells and the record table,
// not the formatting emission.

#include "tessera/compiler/ir/numeric_types.hpp"
#include "value_ops.hpp"

#include <cstddef>
#include <optional>
#include <span>
#include <string_view>

namespace tessera::compiler::codegen::internal {

// Defined in `value_ops.cpp` (the record-table walk it and this file share).
std::string_view record_member_type(std::span<const ir::RecordType> records,
                                    std::string_view type_name, std::string_view name);
std::string_view declared_ir_type(const ir::Component& component, std::string_view id);

std::optional<TextValueType> text_value_type(std::string_view ir_type) {
    if (ir_type == "bool") {
        return TextValueType::Bool;
    }
    if (ir_type == "int") {
        return TextValueType::Int;
    }
    if (ir::is_floating_type(ir_type) || ir_type == "length") {
        return TextValueType::Float;
    }
    if (ir_type == "string" || ir_type == "color") {
        return TextValueType::String;
    }
    return std::nullopt;
}

// The declared IR type of a component field reference (`state::x`, `prop::x`, `anim::x`), or an
// empty view when `id` names no declared cell. A dotted id is *not* resolved here: the caller
// splits it first, because the base has to be looked up and the rest walked through the record
// table.
std::string_view declared_ir_type(const ir::Component& component, std::string_view id) {
    for (const ir::State& state : component.state) {
        if (state.id == id) {
            return state.type;
        }
    }
    for (const ir::Prop& prop : component.props) {
        if ("prop::" + prop.name == id) {
            // ADR-131: a named slot read as a value is its presence.
            return prop.type == "element" ? std::string_view("bool") : std::string_view(prop.type);
        }
    }
    for (const ir::AnimatedValue& value : component.animated_values) {
        if (value.id == id) {
            return value.type;
        }
    }
    // An `environment` hook value (issue #692): `useBreakpoint()` returns a string, so a Text that
    // renders it is printable like any other string cell.
    for (const ir::Environment& env : component.environment) {
        if (env.id == id) {
            return env.type;
        }
    }
    // A `useObservable` read has the manifest's declared type (ADR-050 open question 6).
    for (const ir::Observable& observable : component.observables) {
        if (observable.id == id) {
            return observable.type;
        }
    }
    // A resource's `.status` is the lower-case status word (pending-ui-v1.md section 3.4). Its
    // `.data` has the service method's result type, which the IR does not carry, so it has no
    // printable type here.
    for (const ir::Resource& resource : component.resources) {
        if (resource.id + ".status" == id || resource.id + ".error" == id) {
            return "string";
        }
        if (!resource.type.empty() && resource.id + ".data" == id) {
            return resource.type;
        }
    }
    // A behavior output (ADR-064 item 7): `beh::<name>.<field>` is printable when the manifest
    // declares the field's type, which is what makes `<Text>{press.pressed}</Text>` work.
    for (const ir::Behavior& behavior : component.behaviors) {
        for (const ir::BehaviorOutput& output : behavior.outputs) {
            if (behavior.id + "." + output.name == id) {
                return output.type;
            }
        }
    }
    return {};
}

// One step of a member path: the declared type of field `name` in record `type_name`, or an empty
// view when either the record or the member is unknown.
std::string_view record_member_type(std::span<const ir::RecordType> records,
                                    std::string_view type_name, std::string_view name) {
    for (const ir::RecordType& record : records) {
        if (record.name != type_name) {
            continue;
        }
        for (const ir::RecordMember& member : record.members) {
            if (member.name == name) {
                return member.type;
            }
        }
        return {};
    }
    return {};
}

// The text family of a dotted id: the longest cell prefix that names a declared cell decides the
// base, and the remainder is a member path (ir-v1-expr.md section 4.3, "dotted members"). The
// evaluator resolves `ExprKind::Ref` exactly this way and is the reference implementation.
//
// A record-typed *cell* has no printable form; its *member* does. The lookup therefore has to reach
// the member's declared type, never the cell's, which is what the first loop's `text_value_type`
// would otherwise report.
std::optional<TextValueType> dotted_text_type(const ir::Component& component,
                                              std::span<const ir::RecordType> records,
                                              std::string_view id) {
    // Walk the dots from the right: the base is the longest prefix that names a cell, so `a.b.c`
    // tries `a.b` before `a` when both could be cells.
    for (std::size_t dot = id.rfind('.'); dot != std::string_view::npos;
         dot = dot == 0 ? std::string_view::npos : id.rfind('.', dot - 1)) {
        const std::string_view base = id.substr(0, dot);
        const std::string_view type_name = declared_ir_type(component, base);
        if (type_name.empty()) {
            continue;
        }
        // The base names a cell whose type is a record: walk the remaining path through the table.
        std::string_view current = type_name;
        // A field of a nullable prop or state is typed as the field, so that `emit_expr` is reached
        // and names the fix (`u?.name`).
        constexpr std::string_view kOptional = "optional<";
        if ((base.starts_with("prop::") || base.starts_with("state::")) &&
            current.starts_with(kOptional) && current.ends_with('>')) {
            current = current.substr(kOptional.size(), current.size() - kOptional.size() - 1);
        }
        std::string_view rest = id.substr(dot + 1);
        while (!rest.empty()) {
            const std::size_t next = rest.find('.');
            const std::string_view name =
                next == std::string_view::npos ? rest : rest.substr(0, next);
            current = record_member_type(records, current, name);
            if (current.empty()) {
                return std::nullopt;
            }
            if (next == std::string_view::npos) {
                break;
            }
            rest = rest.substr(next + 1);
        }
        return text_value_type(current);
    }
    return std::nullopt;
}

std::optional<TextValueType> declared_text_type(const ir::Component& component,
                                                std::span<const ir::RecordType> records,
                                                std::string_view id) {
    if (const std::string_view type = declared_ir_type(component, id); !type.empty()) {
        return text_value_type(type);
    }
    // A dotted member read into a record-typed cell (#827). Only reached when the whole id is not
    // itself a declared name, so an id that happens to contain a dot but names a cell still takes
    // the branch above.
    return dotted_text_type(component, records, id);
}

} // namespace tessera::compiler::codegen::internal

// SPDX-License-Identifier: MIT

// The value members of a generated component struct (props, state cells, refs, animated values),
// split out of `emit_header.cpp` at its size budget.

#include "core/emit_common.hpp"
#include "emit_header_members.hpp"
#include "events/emit_events.hpp"
#include "expr/emit_expr.hpp"
#include "props/emit_props.hpp"

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <variant>

namespace tessera::compiler::codegen::internal {
namespace {

bool fail(std::string& error, std::string message) {
    error = "TESSERA_CODEGEN_UNSUPPORTED: " + std::move(message);
    return false;
}

bool is_list_cpp_type(std::string_view cpp) {
    return cpp.rfind("std::vector<", 0) == 0; // an IR array initial is a braced list only for these
}

} // namespace

bool emit_value_members(CppWriter& writer, const ir::Component& component,
                        const ir::IrModule& module, std::string& error) {
    // Props come first: a state/animated initializer may read one (IR allows it), and a
    // member initializer can only name a member declared before it.
    for (const ir::Prop& prop : component.props) {
        if (prop.type == "children" || prop.type == "list<element>") {
            continue; // a slot declaration is not a generated field (ir-v1 section 3.4, ADR-131)
        }
        std::optional<std::string> type = cpp_type(prop.type, module.types);
        if (!type) {
            // A record-typed prop is a callback prop, stored as a generated callable.
            const std::string callback = callback_prop_type(prop.type);
            if (!callback.empty()) {
                type = callback;
            }
        }
        if (!type) {
            return fail(error, "prop `" + prop.name + "` has a type with no C++ form (`" +
                                   prop.type + "`)");
        }
        if (!is_value_prop_type(prop.type, module.types) && prop.default_value) {
            return fail(error, "callback prop `" + prop.name + "` has no default value");
        }
        std::string initial = "{}";
        if (prop.default_value && is_value_prop_type(prop.type, module.types)) {
            if (prop.default_value->kind == ir::ExprKind::Array && !is_list_cpp_type(*type)) {
                return fail(error, "prop `" + prop.name +
                                       "` has an array default but its type is not a list");
            }
            ExprEmission value = emit_initializer_expr(*prop.default_value, component);
            if (!value.error.empty()) {
                return fail(error, value.error);
            }
            // An array default and a record value already carry their braces; a scalar default is
            // brace-initialized.
            const bool braced = prop.default_value->kind == ir::ExprKind::Array ||
                                prop.default_value->kind == ir::ExprKind::Record;
            initial = braced ? value.text : "{" + value.text + "}";
        }
        writer.line("// prop `" + prop.name + "`.");
        writer.line(*type + " " + member_name("prop::" + prop.name) + " = " + initial + ";");
    }
    for (const ir::State& state : component.state) {
        const std::optional<std::string> type = cpp_type(state.type, module.types);
        if (!type) {
            return fail(error, "state `" + state.name + "` has a type with no C++ form (`" +
                                   state.type + "`)");
        }
        if (state.initial && state.initial->kind == ir::ExprKind::Array &&
            !is_list_cpp_type(*type)) {
            return fail(error, "state `" + state.name + "` has an array initial but its type `" +
                                   state.type + "` is not a list");
        }
        ExprEmission initial = state.initial ? emit_initializer_expr(*state.initial, component)
                                             : ExprEmission{"{}", {}};
        if (!initial.error.empty()) {
            return fail(error, initial.error);
        }
        // A `float` cell is 32 bit (#1887 slice 3b): a fraction literal gets the `F` suffix and any
        // other initial narrows explicitly, so MSVC's truncation warnings stay quiet under /WX.
        if (state.type == "float" && initial.text != "{}") {
            const bool fraction = state.initial && state.initial->kind == ir::ExprKind::Literal &&
                                  std::holds_alternative<double>(state.initial->literal);
            initial.text =
                fraction ? initial.text + "F" : "static_cast<float>(" + initial.text + ")";
        }
        writer.line("// useState `" + state.name + "`.");
        writer.line(*type + " " + member_name(state.id) + " = " + initial.text + ";");
        if (state.initial && reads_prop(*state.initial)) {
            // The member initializer above only gives the declared prop default; build() re-seeds
            // the state once from the props the owner has written by then (issue #1055).
            writer.line("bool " + state_seeded_name(state.id) + " = false;");
        }
    }
    for (const ir::Ref& ref : component.refs) {
        writer.line("// useRef `" + ref.name + "` (assigned in build() to its target node).");
        writer.line("tessera::ui::Node* " + member_name(ref.id) + " = nullptr;");
    }
    for (const ir::AnimatedValue& value : component.animated_values) {
        const std::optional<std::string> type = cpp_type(value.type, module.types);
        if (!type) {
            return fail(error, "animated value `" + value.name + "` has a type with no C++ form");
        }
        ExprEmission initial = value.initial ? emit_initializer_expr(*value.initial, component)
                                             : ExprEmission{"{}", {}};
        if (!initial.error.empty()) {
            return fail(error, initial.error);
        }
        writer.line("// useAnimatedValue `" + value.name +
                    "`: the sampled value every read uses, and its controller (ticked by the");
        writer.line("// host's UpdateScheduler; see tick_animations).");
        writer.line(*type + " " + member_name(value.id) + " = " + initial.text + ";");
        writer.line("tessera::ui::animation::AnimatedScalar " + animated_controller_name(value.id) +
                    "{" + member_name(value.id) + "};");
        if (animated_has_completion(component, value.id)) {
            writer.line("// 1-based index of the handler the current set runs when it completes (0 "
                        "= none).");
            writer.line("int " + animated_on_complete_name(value.id) + " = 0;");
        }
    }
    return true;
}

} // namespace tessera::compiler::codegen::internal

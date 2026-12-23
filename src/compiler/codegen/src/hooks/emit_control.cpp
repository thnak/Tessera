// SPDX-License-Identifier: MIT

// Control-flow actions as C++ statements: `If` (ADR-066 item 2), `ForEach` (ADR-111 item 1) and
// the loop jumps / early return (issue #1533). Split from `emit_expr_actions.cpp` at the
// file-size limit, so the jumps live with the loop that consumes them.
// Split from `emit_expr_actions.cpp`, which reached the file-size limit.

#include "emit_control.hpp"
#include "emit_expr_actions.hpp"
#include "emit_payload_locals.hpp"
#include "emit_render_reads.hpp"
#include "emit_state_set.hpp"
#include "expr/emit_expr.hpp"
#include "plan/emit_dynamic_plan_util.hpp"

#include <algorithm>
#include <cstdio>
#include <optional>
#include <string>
#include <vector>

namespace tessera::compiler::codegen::internal {

using plan_detail::list_element_type;
using plan_detail::loop_source_type;
using plan_detail::reserved_loop_local;

bool emit_jump_action(const ir::Action& action, std::string& body) {
    // Issue #1533: a loop jump is the real C++ jump of the generated `for`; the validator has
    // already placed it inside that loop (never in a try, never in an async body). An early
    // return jumps to the handler trailer label the sync emitter writes after the body, so the
    // effect flush and the schedule below it still run exactly once.
    if (action.kind == ir::ActionKind::Break) {
        body += "break;\n";
        return true;
    }
    if (action.kind == ir::ActionKind::Continue) {
        body += "continue;\n";
        return true;
    }
    if (action.kind == ir::ActionKind::Return) {
        body += "goto tessera_return;\n";
        return true;
    }
    return false;
}

namespace {

constexpr const char* kScopeMember = "view_transition_scope_";

// A float literal that C++ reads as `float`: `320` becomes `320.0f`.
std::string float_literal(double value) {
    char buffer[64];
    std::snprintf(buffer, sizeof buffer, "%.9g", value);
    std::string text = buffer;
    if (text.find_first_of(".eE") == std::string::npos) {
        text += ".0";
    }
    return text + "f";
}

std::string cpp_string_literal(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        if (c == '"' || c == '\\') {
            out += '\\';
        }
        out += c;
    }
    return out + "\"";
}

// ADR-151: `startViewTransition` hands its update to the window's `ViewTransitionHost`. The update
// is a closure the host calls at a tick boundary after this handler returned, so it captures the
// handler's locals and payload by value; with no host (a headless harness) it runs at once, which
// is the one thing the update must do either way. It schedules its own update because the
// handler's trailer ran long before it. The closure holds `this`, so it goes through the
// component's `ViewTransitionScope`: an unmounted or destroyed component's update does nothing.
bool emit_view_transition_action(const ir::Action& action, const ir::Component& component,
                                 std::span<const ir::Param> params,
                                 std::span<const ir::RecordType> records, std::string& body,
                                 std::string& error) {
    // The update runs after this handler's render is gone, over what the handler saw.
    // An async handler has copied its own reads already; the closure captures those.
    std::vector<ir::Param> reads = render_reads(action.then_actions, component);
    std::erase_if(reads, [&](const ir::Param& read) {
        return std::ranges::find(params, read.name, &ir::Param::name) != params.end();
    });
    std::vector<ir::Param> scope(params.begin(), params.end());
    scope.insert(scope.end(), reads.begin(), reads.end());
    std::optional<std::string> update =
        emit_actions(action.then_actions, component, scope, records, error);
    if (!update) {
        return false;
    }
    std::string spec = "tessera::ui::animation::ViewTransitionSpec tessera_vt_spec;\n";
    const auto effect = [&]() -> const char* {
        if (action.method == "circle-reveal") {
            return "CircleReveal";
        }
        if (action.method == "wipe") {
            return "Wipe";
        }
        if (action.method == "slide") {
            return "Slide";
        }
        return action.method.empty() ? nullptr : "Crossfade";
    }();
    if (effect != nullptr) {
        spec += std::string("tessera_vt_spec.effect = "
                            "tessera::ui::animation::ViewTransitionEffect::") +
                effect + ";\n";
    }
    if (action.target == "pointer" || action.target == "center") {
        spec += std::string("tessera_vt_spec.origin.kind = "
                            "tessera::ui::animation::ViewTransitionOriginKind::") +
                (action.target == "pointer" ? "Pointer" : "Center") + ";\n";
    }
    if (action.duration_ms) {
        spec += "tessera_vt_spec.duration_ms = " + float_literal(*action.duration_ms) + ";\n";
    }
    if (!action.easing.empty()) {
        spec += "tessera_vt_spec.easing = tessera::ui::animation::parse_easing(" +
                cpp_string_literal(action.easing) + ").easing;\n";
    }
    if (action.callee == "crossfade") {
        spec += "tessera_vt_spec.reduced_motion = "
                "tessera::ui::animation::ViewTransitionReducedMotion::Crossfade;\n";
    }
    if (needs_state_batch(action.then_actions)) {
        update->insert(0, "const tessera::ui::StateBatch tessera_batch;\n");
    }
    body += "{\n" + render_copy_lines(reads) +
            "auto tessera_vt_update = " + std::string(kScopeMember) + ".guard([=, this] {\n" +
            *update + "schedule_update();\n});\n" + spec +
            "if (auto* const tessera_vt_host = "
            "std::get<tessera::appfw::ViewTransitionHost*>(services_)) {\n"
            "tessera_vt_host->start(tessera_vt_update, tessera_vt_spec);\n"
            "} else {\ntessera_vt_update();\n}\n}\n";
    return true;
}

} // namespace

bool uses_view_transitions(const ir::Component& component) {
    return std::ranges::any_of(component.services, [](const ir::Service& service) {
        return service.type == "tessera::appfw::ViewTransitionHost";
    });
}

void emit_view_transition_fields(CppWriter& writer, const ir::Component& component) {
    if (uses_view_transitions(component)) {
        writer.line("// ADR-151: a transition's update runs at a later tick; unmount cancels it.");
        writer.line("tessera::appfw::ViewTransitionScope " + std::string(kScopeMember) + ";");
    }
}

void emit_view_transition_unmount(CppWriter& writer, const ir::Component& component) {
    if (uses_view_transitions(component)) {
        writer.line(std::string(kScopeMember) + ".cancel();");
    }
}

bool emit_control_action(const ir::Action& action, const ir::Component& component,
                         std::span<const ir::Param> params, std::span<const ir::RecordType> records,
                         std::string& body, std::string& error) {
    if (action.kind == ir::ActionKind::ViewTransition) {
        return emit_view_transition_action(action, component, params, records, body, error);
    }
    if (action.kind == ir::ActionKind::If) {
        // The branches go through `emit_actions`, so nesting needs no special case. The guard is
        // the condition, which is why this runs before the guarded-statement path.
        if (!action.guard) {
            error = "an `if` action has no condition";
            return false;
        }
        const ExprEmission condition =
            emit_expr(*action.guard, component, payload_field_locals(params));
        if (!condition.error.empty()) {
            error = condition.error;
            return false;
        }
        std::optional<std::string> then_body =
            emit_actions(action.then_actions, component, params, records, error);
        if (!then_body) {
            return false;
        }
        body += "if (" + condition_text(*action.guard, condition.text) + ") {\n" + *then_body + "}";
        if (!action.else_actions.empty()) {
            std::optional<std::string> else_body =
                emit_actions(action.else_actions, component, params, records, error);
            if (!else_body) {
                return false;
            }
            body += " else {\n" + *else_body + "}";
        }
        body += "\n";
        return true;
    }
    // `for (const auto& item : <source>) { ... }`. The item's IR type comes from the declared
    // `list<T>` of the source's innermost ref, so the body reads it like any typed handler
    // parameter. A derived source (`filter`/`slice`) is a temporary the range-for keeps alive.
    if (!action.value || action.item.empty()) {
        error = "a `forEach` action needs a source and an item";
        return false;
    }
    if (reserved_loop_local(action.item)) {
        error = "the loop item `" + action.item +
                "` must not shadow generated code names (`node_*`, `tessera_*`, ...); rename it";
        return false;
    }
    const std::optional<std::string> source_type =
        loop_source_type(component, *action.value, records);
    const std::optional<std::string> element =
        source_type ? list_element_type(*source_type) : std::nullopt;
    if (!element) {
        error = "the loop source of a handler `for...of` has no declared `list<T>` type";
        return false;
    }
    const ExprEmission source = emit_expr(*action.value, component, payload_field_locals(params));
    if (!source.error.empty()) {
        error = source.error;
        return false;
    }
    std::vector<ir::Param> inner(params.begin(), params.end());
    inner.push_back(ir::Param{"", std::string(kActionLoopBoundary)});
    inner.push_back(ir::Param{action.item, *element});
    std::optional<std::string> loop_body =
        emit_actions(action.then_actions, component, inner, records, error);
    if (!loop_body) {
        return false;
    }
    // A body that never reads the item is valid TSX, so the local must not warn.
    body += "for ([[maybe_unused]] const auto& " + action.item + " : " + source.text + ") {\n" +
            *loop_body + "}\n";
    return true;
}

} // namespace tessera::compiler::codegen::internal

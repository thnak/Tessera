// SPDX-License-Identifier: MIT

// The action half of the build-time library component IR writer (issue #1800). Handlers carry the
// component's behavior, so the compiled-component registry needs their full action bodies; this TU
// keeps the action encoder out of `emit_library_hooks.cpp`, which owns the declaration fields.

#include "emit_library_actions.hpp"
#include "emit_library_components_internal.hpp"

#include <charconv>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace ir = tessera::compiler::ir;

// A double literal that parses back to the same value: `to_chars` is shortest-round-trip, and the
// `.0` suffix keeps an integral spelling a double (the same rule the expression encoder uses).
bool double_source(double value, std::string& out) {
    char buffer[64];
    const auto result = std::to_chars(buffer, buffer + sizeof buffer, value);
    if (result.ec != std::errc{}) {
        return false;
    }
    out.assign(buffer, result.ptr);
    if (out.find_first_of(".eE") == std::string::npos) {
        out += ".0";
    }
    return true;
}

bool expr_of(const ir::ExprPtr& expr, std::string& out, std::string& error, std::string_view what) {
    if (!expr) {
        error = "`" + std::string(what) + "` has no expression";
        return false;
    }
    if (!expr_source(*expr, out, error)) {
        error = "`" + std::string(what) + "`: " + error;
        return false;
    }
    return true;
}

const char* action_kind(ir::ActionKind kind) {
    switch (kind) {
    case ir::ActionKind::Set:
        return "Set";
    case ir::ActionKind::AnimSet:
        return "AnimSet";
    case ir::ActionKind::Focus:
        return "Focus";
    case ir::ActionKind::Blur:
        return "Blur";
    case ir::ActionKind::CallProp:
        return "CallProp";
    case ir::ActionKind::If:
        return "If";
    case ir::ActionKind::Dispatch:
        return "Dispatch";
    case ir::ActionKind::CallService:
        return "CallService";
    case ir::ActionKind::StopPropagation:
        return "StopPropagation";
    case ir::ActionKind::StartTimer:
        return "StartTimer";
    case ir::ActionKind::ClearTimer:
        return "ClearTimer";
    case ir::ActionKind::Await:
        return "Await";
    case ir::ActionKind::Try:
        return "Try";
    case ir::ActionKind::Mutate:
        return "Mutate";
    case ir::ActionKind::FieldArray:
        return "FieldArray";
    case ir::ActionKind::ForEach:
        return "ForEach";
    case ir::ActionKind::ScrollIntoView:
        return "ScrollIntoView";
    case ir::ActionKind::ScrollTo:
        return "ScrollTo";
    case ir::ActionKind::ScrollBy:
        return "ScrollBy";
    case ir::ActionKind::PreventDefault:
        return "PreventDefault";
    case ir::ActionKind::Join:
        return "Join";
    case ir::ActionKind::OverlayFocusFirst:
        return "OverlayFocusFirst";
    case ir::ActionKind::Break:
        return "Break";
    case ir::ActionKind::Continue:
        return "Continue";
    case ir::ActionKind::Return:
        return "Return";
    case ir::ActionKind::CallContext:
        return "CallContext";
    case ir::ActionKind::CreateTask:
        return "CreateTask";
    case ir::ActionKind::ViewTransition:
        return "ViewTransition";
    }
    return nullptr;
}

bool emit_action_list_impl(std::string& out, const std::vector<ir::Action>& actions,
                           std::string& error);

bool emit_action(std::string& out, const ir::Action& action, std::string& error) {
    const char* kind = action_kind(action.kind);
    if (kind == nullptr) {
        error = "an action kind has no generated form";
        return false;
    }
    out += "        {\n";
    out += "            ir::Action action;\n";
    out += "            action.kind = ir::ActionKind::" + std::string(kind) + ";\n";
    if (!action.target.empty()) {
        out += "            action.target = " + quoted(action.target) + ";\n";
    }
    if (action.value) {
        std::string value;
        if (!expr_source(*action.value, value, error)) {
            error = "action `" + std::string(kind) + "` value: " + error;
            return false;
        }
        out += "            action.value = " + value + ";\n";
    }
    if (!action.animate) {
        out += "            action.animate = false;\n";
    }
    if (!action.action.empty()) {
        out += "            action.action = " + quoted(action.action) + ";\n";
    }
    if (action.duration_ms) {
        std::string value;
        if (!double_source(*action.duration_ms, value)) {
            error = "an action duration has no generated form";
            return false;
        }
        out += "            action.duration_ms = " + value + ";\n";
    }
    if (!action.easing.empty()) {
        out += "            action.easing = " + quoted(action.easing) + ";\n";
    }
    if (action.spring) {
        std::string stiffness;
        std::string damping;
        std::string mass;
        if (!double_source(action.spring->stiffness, stiffness) ||
            !double_source(action.spring->damping, damping) ||
            !double_source(action.spring->mass, mass)) {
            error = "a spring timing has no generated form";
            return false;
        }
        out += "            action.spring = ir::SpringTiming{" + stiffness + ", " + damping + ", " +
               mass + "};\n";
    }
    if (!action.on_complete.empty()) {
        out += "            action.on_complete = " + quoted(action.on_complete) + ";\n";
    }
    if (action.guard) {
        std::string guard;
        if (!expr_source(*action.guard, guard, error)) {
            error = "action `" + std::string(kind) + "` guard: " + error;
            return false;
        }
        out += "            action.guard = " + guard + ";\n";
    }
    if (action.transition) {
        out += "            action.transition = true;\n";
    }
    if (!action.then_actions.empty()) {
        std::string then;
        if (!emit_action_list_impl(then, action.then_actions, error)) {
            return false;
        }
        out += "            action.then_actions = " + then + ";\n";
    }
    if (!action.else_actions.empty()) {
        std::string otherwise;
        if (!emit_action_list_impl(otherwise, action.else_actions, error)) {
            return false;
        }
        out += "            action.else_actions = " + otherwise + ";\n";
    }
    if (!action.method.empty()) {
        out += "            action.method = " + quoted(action.method) + ";\n";
    }
    for (std::size_t i = 0; i < action.args.size(); ++i) {
        std::string arg;
        if (!expr_of(action.args[i], arg, error, "action argument")) {
            return false;
        }
        out += "            action.args.push_back(" + arg + ");\n";
    }
    if (!action.callback.empty()) {
        out += "            action.callback = " + quoted(action.callback) + ";\n";
    }
    if (!action.callee.empty()) {
        out += "            action.callee = " + quoted(action.callee) + ";\n";
    }
    if (!action.result.empty()) {
        out += "            action.result = " + quoted(action.result) + ";\n";
    }
    if (!action.result_type.empty()) {
        out += "            action.result_type = " + quoted(action.result_type) + ";\n";
    }
    if (!action.catch_actions.empty()) {
        std::string caught;
        if (!emit_action_list_impl(caught, action.catch_actions, error)) {
            return false;
        }
        out += "            action.catch_actions = " + caught + ";\n";
    }
    if (!action.finally_actions.empty()) {
        std::string finally;
        if (!emit_action_list_impl(finally, action.finally_actions, error)) {
            return false;
        }
        out += "            action.finally_actions = " + finally + ";\n";
    }
    if (action.has_catch) {
        out += "            action.has_catch = true;\n";
    }
    if (action.idempotent) {
        out += "            action.idempotent = true;\n";
    }
    if (!action.item.empty()) {
        out += "            action.item = " + quoted(action.item) + ";\n";
    }
    if (action.keep_alive) {
        out += "            action.keep_alive = true;\n";
    }
    if (action.latest_callback) {
        out += "            action.latest_callback = true;\n";
    }
    out += "            actions.push_back(std::move(action));\n";
    out += "        }\n";
    return true;
}

bool emit_action_list_impl(std::string& out, const std::vector<ir::Action>& actions,
                           std::string& error) {
    out += "[] {\n            std::vector<ir::Action> actions;\n";
    for (const ir::Action& action : actions) {
        if (!emit_action(out, action, error)) {
            return false;
        }
    }
    out += "            return actions;\n        }()";
    return true;
}

} // namespace

bool emit_action_list(std::string& out, const std::vector<ir::Action>& actions,
                      std::string& error) {
    return emit_action_list_impl(out, actions, error);
}

} // namespace tessera::compiler::codegen::cli::internal

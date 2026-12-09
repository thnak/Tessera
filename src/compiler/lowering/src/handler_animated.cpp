// SPDX-License-Identifier: MIT

// The animated-value `.set(value, { animate, duration, easing, spring, onComplete })` handler call
// (docs/specs/ir-v1.md section 2.1). Split from handler_actions.cpp, which reached the 500-line
// limit; the subject is the animation options, not the setter forms around them.

#include "handler_control_internal.hpp"
#include "hook_lowering_internal.hpp"

#include <cmath>
#include <optional>
#include <string>
#include <utility>

namespace tessera::compiler::lowering::internal {
namespace {

constexpr std::string_view kBodyRule =
    "an inline handler body is a sequence of setter calls and animated-value `.set(...)` calls "
    "(jsx-subset-v1.md section 9.2)";

// The `spring` option: `true` (all defaults) or an object literal of optional number-literal
// `stiffness`, `damping` and `mass`. Ranges are the IR validator's job.
bool spring_option(const jsx::Expr& value, ir::SpringTiming& spring) {
    if (value.kind == jsx::ExprKind::Boolean) {
        return value.boolean;
    }
    if (value.kind != jsx::ExprKind::Object) {
        return false;
    }
    bool seen_stiffness = false;
    bool seen_damping = false;
    bool seen_mass = false;
    for (const jsx::ObjectProperty& property : value.properties) {
        const jsx::Expr* number = property.value.get();
        if (number == nullptr || number->kind != jsx::ExprKind::Number ||
            !std::isfinite(number->number)) {
            return false;
        }
        bool* seen = nullptr;
        double* field = nullptr;
        if (property.key == "stiffness") {
            seen = &seen_stiffness;
            field = &spring.stiffness;
        } else if (property.key == "damping") {
            seen = &seen_damping;
            field = &spring.damping;
        } else if (property.key == "mass") {
            seen = &seen_mass;
            field = &spring.mass;
        } else {
            return false;
        }
        if (*seen) {
            return false;
        }
        *seen = true;
        *field = number->number;
    }
    return true;
}

// The options of an animated-value setter (jsx-subset-v1.md section 7): `animate` (boolean),
// `duration` (a non-negative number literal, milliseconds), `easing` (a string literal),
// `spring` (`true` or an object of number literals) and `onComplete` (the name of a parameterless
// inline handler of the component). They are literals or names so the IR stays static; anything
// else is rejected rather than ignored. Whether the easing text is valid and whether the
// combination makes sense is the IR validator's job.
bool animated_options(HookState& state, const jsx::Expr& options, ir::Action& action) {
    constexpr const char* kShape =
        "the options of an animated-value setter are `{ animate, duration, easing, spring, "
        "onComplete }` with a boolean, a non-negative number literal (ms), a string literal, "
        "`true` or an object literal of `stiffness`, `damping` and `mass` number literals, and "
        "the name of a parameterless inline handler declared in this component";
    if (options.kind != jsx::ExprKind::Object) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED", kShape, options.span);
        return false;
    }
    bool seen_animate = false;
    bool seen_duration = false;
    bool seen_easing = false;
    bool seen_spring = false;
    bool seen_on_complete = false;
    for (const jsx::ObjectProperty& property : options.properties) {
        const jsx::Expr* value = property.value.get();
        if (value == nullptr) {
            fail_hook(state, "TESSERA_IR_UNSUPPORTED", kShape, options.span);
            return false;
        }
        const bool is_animate = property.key == "animate" && !seen_animate;
        const bool is_duration = property.key == "duration" && !seen_duration;
        const bool is_easing = property.key == "easing" && !seen_easing;
        const bool is_spring = property.key == "spring" && !seen_spring;
        const bool is_on_complete = property.key == "onComplete" && !seen_on_complete;
        if (is_animate && value->kind == jsx::ExprKind::Boolean) {
            seen_animate = true;
            action.animate = value->boolean;
        } else if (is_duration && value->kind == jsx::ExprKind::Number &&
                   std::isfinite(value->number) && value->number >= 0.0) {
            seen_duration = true;
            action.duration_ms = value->number;
        } else if (is_easing && value->kind == jsx::ExprKind::String) {
            seen_easing = true;
            action.easing = value->text;
        } else if (is_spring && spring_option(*value, action.spring.emplace())) {
            seen_spring = true;
        } else if (is_on_complete && value->kind == jsx::ExprKind::Identifier) {
            std::optional<std::string> id = inline_handler_id(state, value->text);
            if (!id) {
                fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                          "onComplete `" + value->text +
                              "` is not a parameterless inline handler declared in this component",
                          value->span, kShape);
                return false;
            }
            seen_on_complete = true;
            action.on_complete = std::move(*id);
        } else {
            fail_hook(state, "TESSERA_IR_UNSUPPORTED", kShape, value->span);
            return false;
        }
    }
    return true;
}

} // namespace

std::optional<ir::Action> lower_animated_set(HookState& state, const jsx::Expr& call,
                                             const jsx::Expr& callee, ComponentNames& names) {
    // `v.set(value)` or `v.set(value, { animate, duration, easing, spring, onComplete })`.
    if (call.operands.size() < 2 || call.operands.size() > 3 || !callee.operands[0]) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED",
                  "an animated-value setter takes a value and optional `{ animate, duration, "
                  "easing, spring, onComplete }`",
                  call.span, kBodyRule);
        return std::nullopt;
    }
    const jsx::Expr& receiver = *callee.operands[0];
    const rules::Symbol* animated = receiver.kind == jsx::ExprKind::Identifier
                                        ? state.context.analysis.find(receiver.text)
                                        : nullptr;
    if (animated == nullptr || animated->kind != rules::SymbolKind::AnimatedValue) {
        fail_hook(state, "TESSERA_IR_UNSUPPORTED", kBodyRule, call.span);
        return std::nullopt;
    }
    ir::Action action;
    action.kind = ir::ActionKind::AnimSet;
    if (call.operands.size() == 3 && !animated_options(state, *call.operands[2], action)) {
        return std::nullopt;
    }
    ir::ExprPtr value = lower_component_expression(state, *call.operands[1], names);
    if (!value) {
        return std::nullopt;
    }
    action.target = "anim::" + animated->name;
    action.value = std::move(value);
    return action;
}

} // namespace tessera::compiler::lowering::internal

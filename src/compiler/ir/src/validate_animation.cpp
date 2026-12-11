// SPDX-License-Identifier: MIT

// Animation-option validation (split out of `validate_actions.cpp` so that file stays under the
// 500-line hard limit): the spring bounds, the timing-option rules and the `onComplete` target
// check, called once per action by `validate_actions`.

#include "validate_internal.hpp"
#include "validate_record_detail.hpp"

#include <cmath>
#include <string>

namespace tessera::compiler::ir {

bool in_range(double value, double low, double high, bool low_inclusive) {
    return std::isfinite(value) && value <= high && (low_inclusive ? value >= low : value > low);
}

void validate_spring(ValidationContext& context, const SpringTiming& spring, const Action& action,
                     const SourceSpan& where) {
    if (action.duration_ms.has_value() || !action.easing.empty()) {
        context.report("TESSERA_IR_ANIMATION", "a spring cannot take a duration or easing", where);
    }
    if (!in_range(spring.stiffness, 0.0, 100000.0, false)) {
        context.report("TESSERA_IR_ANIMATION", "spring stiffness must be in (0, 100000]", where);
    }
    if (!in_range(spring.damping, 0.0, 10000.0, true)) {
        context.report("TESSERA_IR_ANIMATION", "spring damping must be in [0, 10000]", where);
    }
    if (!in_range(spring.mass, 0.0, 1000.0, false)) {
        context.report("TESSERA_IR_ANIMATION", "spring mass must be in (0, 1000]", where);
    }
}

// Timing options exist on `animSet` only, are meaningless when `animate` is false, and are bounded
// so a generated tween always finishes (ir-v1.md section 2.1).
void validate_animation_options(ValidationContext& context, const Action& action,
                                const SourceSpan& where) {
    const bool has_timing =
        action.duration_ms.has_value() || !action.easing.empty() || action.spring.has_value();
    if (!has_timing) {
        return;
    }
    if (action.kind != ActionKind::AnimSet) {
        context.report("TESSERA_IR_ANIMATION",
                       "only an `animSet` action takes duration, easing or spring", where);
        return;
    }
    if (!action.animate) {
        context.report("TESSERA_IR_ANIMATION",
                       "`animate: false` snaps, so it cannot take a duration, easing or spring",
                       where);
    }
    if (action.spring.has_value()) {
        validate_spring(context, *action.spring, action, where);
    }
    if (action.duration_ms.has_value() &&
        (!std::isfinite(*action.duration_ms) || *action.duration_ms < 0.0 ||
         *action.duration_ms > record_detail::kMaxAnimationMs)) {
        context.report("TESSERA_IR_ANIMATION", "duration must be 0..60000 ms", where);
    }
    if (!action.easing.empty() && !record_detail::valid_easing(action.easing)) {
        context.report("TESSERA_IR_ANIMATION",
                       "easing must be linear, ease, ease-in, ease-out, ease-in-out or "
                       "cubic-bezier(x1, y1, x2, y2) with x in [0, 1]",
                       where);
    }
}

// `onComplete` is the `handler::N` of a parameterless handler of the same component; only an
// `animSet` completes. A handler that completes into itself is allowed: the runtime bounds it.
void validate_on_complete(ValidationContext& context, const ComponentScope& scope,
                          const Action& action, const SourceSpan& where) {
    if (action.on_complete.empty()) {
        return;
    }
    if (action.kind != ActionKind::AnimSet) {
        context.report("TESSERA_IR_ANIMATION", "only an `animSet` action takes onComplete", where);
        return;
    }
    const Handler* target = nullptr;
    if (scope.component != nullptr) {
        for (const auto& handler : scope.component->handlers) {
            if (handler.id == action.on_complete) {
                target = &handler;
                break;
            }
        }
    }
    if (target == nullptr) {
        context.report("TESSERA_IR_UNRESOLVED",
                       "onComplete `" + action.on_complete + "` is not a handler of this component",
                       where);
    } else if (!target->params.empty()) {
        context.report("TESSERA_IR_ANIMATION",
                       "onComplete handler `" + action.on_complete + "` must take no parameters",
                       where);
    }
}

} // namespace tessera::compiler::ir

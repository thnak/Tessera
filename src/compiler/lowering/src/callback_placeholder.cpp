// SPDX-License-Identifier: MIT

// The options of a behavior are positional at run time, so a callback that is omitted before a
// written one (`useDraggable`'s `onDragStart` with only `onDragEnd`) keeps its place.

#include "hook_lowering_internal.hpp"

#include <string>

namespace tessera::compiler::lowering::internal {

bool writes_later_callback(const jsx::HookEntry& hook, const jsx::HookParam& field,
                           const jsx::Expr* options) {
    if (options == nullptr) {
        return false;
    }
    for (const jsx::HookParam& param : hook.params) {
        bool after = false;
        for (const jsx::HookParam& other : param.fields) {
            if (&other == &field) {
                after = true;
                continue;
            }
            if (!after || other.kind != "handler") {
                continue;
            }
            for (const jsx::ObjectProperty& property : options->properties) {
                if (property.key == other.name && property.value != nullptr) {
                    return true;
                }
            }
        }
    }
    return false;
}

ir::BehaviorArg absent_callback_arg(const std::string& name) {
    // `false` is a value no behavior takes for a handler.
    ir::BehaviorArg arg{};
    arg.name = name;
    arg.expr.kind = ir::ExprKind::Literal;
    arg.expr.literal = false;
    return arg;
}

} // namespace tessera::compiler::lowering::internal

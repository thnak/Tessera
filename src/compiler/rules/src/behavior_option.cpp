// SPDX-License-Identifier: MIT

// One written behavior option against its manifest field (docs/specs/behavior-hooks-v1.md
// section 4). Split from hooks.cpp, which is the hook forms.

#include "behavior_option.hpp"

#include <string>

namespace tessera::compiler::rules {

using jsx::Expr;
using jsx::ExprKind;

// One written option against its manifest field (docs/specs/behavior-hooks-v1.md section 4). A
// callback option is an arrow or the name of a declared handler, taking no more parameters than the
// manifest payload; a value option is never an arrow. False after reporting.
bool check_option_value(Context& ctx, const jsx::HookEntry& hook, const jsx::HookParam& field,
                        const jsx::ObjectProperty& property) {
    if (property.value == nullptr) {
        return true;
    }
    const Expr& value = *property.value;
    if (field.kind != "handler") {
        if (value.kind == ExprKind::Arrow) {
            ctx.error("TESSERA_REACT_HOOK_ARG",
                      "`" + field.name + "` of " + hook.name + " is a value of type " + field.ts +
                          ", not a callback",
                      value.span, "write an expression of type " + field.ts);
            return false;
        }
        return true;
    }
    if (value.kind != ExprKind::Arrow && value.kind != ExprKind::Identifier) {
        ctx.error("TESSERA_REACT_HOOK_ARG",
                  "`" + field.name + "` of " + hook.name + " is a callback (" + field.ts + ")",
                  value.span, "write an arrow of setter calls or the name of a declared handler");
        return false;
    }
    if (value.kind == ExprKind::Arrow && value.params.size() > field.payload.size()) {
        ctx.error("TESSERA_REACT_HOOK_ARG",
                  "the callback `" + field.name + "` of " + hook.name + " passes " +
                      std::to_string(field.payload.size()) + " value(s) and the arrow takes " +
                      std::to_string(value.params.size()),
                  value.span, "drop the extra parameters (" + field.ts + ")");
        return false;
    }
    return true;
}

} // namespace tessera::compiler::rules

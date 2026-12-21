// SPDX-License-Identifier: MIT

// Loop jumps and the early return (issue #1533), split out of `validate_actions.cpp` to keep that
// file under the 500-line hard limit: their rule is placement, not the action's side effect.

#include "validate_internal.hpp"

#include <string>

namespace tessera::compiler::ir {

// Issue #1533: a loop jump or an early return. Placement is the whole rule: a `break`/`continue`
// needs an enclosing `ForEach` (the validator's `jump_loop_depth`, threaded at 0 per handler),
// no jump may sit inside a `Try` (it would strand the finally, and the async emitter cannot
// split a step at a jump), and no jump may sit in an async handler or effect (the step splitter
// owns those bodies). A `return` additionally carries no guard.
void validate_jump(ValidationContext& context, const Action& action, const SourceSpan& where) {
    const char* word = action.kind == ActionKind::Break      ? "`break`"
                       : action.kind == ActionKind::Continue ? "`continue`"
                                                             : "`return`";
    if (!action.target.empty() || action.value) {
        context.report("TESSERA_IR_MALFORMED",
                       std::string(word) + " action carries no target and no value", where);
    }
    if (action.kind == ActionKind::Return && action.guard) {
        context.report("TESSERA_IR_MALFORMED", "a `return` action carries no guard", where);
    }
    if (action.kind != ActionKind::Return && context.jump_loop_depth == 0) {
        context.report("TESSERA_IR_MALFORMED",
                       std::string(word) + " is only valid inside a `forEach` body", where);
    }
    if (context.jump_in_try) {
        context.report("TESSERA_IR_MALFORMED",
                       std::string(word) +
                           " is not supported inside a `try`: it would cross the try boundary",
                       where);
    }
    if (context.jump_async) {
        context.report("TESSERA_IR_MALFORMED",
                       std::string(word) +
                           " is not supported in an async handler or effect: a step boundary "
                           "owns the body",
                       where);
    }
}

} // namespace tessera::compiler::ir

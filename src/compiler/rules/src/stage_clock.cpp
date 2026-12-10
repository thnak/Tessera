// SPDX-License-Identifier: MIT

// `useStageClock()` (ADR-126, docs/design/stage/expressions-and-pipeline.md section 4): the clock
// signal of a Stage's frame expressions.
//
//   const clock = useStageClock();                       // top level of the component body
//   <Group rotation={[0, clock.elapsed * 0.4, 0]} />      // read in a prop of a Stage element
//
// It is a typed value, not a callback and not state: the Stage evaluates the expressions that read
// it once per fixed step, and the component never re-renders for it. There is no `useFrame`
// (ADR-090).

#include "reporter.hpp"

#include <string>

namespace tessera::compiler::rules {

void check_stage_clock(Context& ctx, std::size_t index, const jsx::Statement& statement,
                       const jsx::Expr& call) {
    if (!statement.names.empty()) {
        add_symbol(ctx, statement.names.front(), SymbolKind::StageClock, statement.span, index);
    }
    const bool ok = statement.kind == jsx::StatementKind::Const && !statement.array_pattern &&
                    statement.names.size() == 1 && call.operands.size() == 1 &&
                    call.type_args.empty();
    if (!ok) {
        ctx.error("TESSERA_REACT_HOOK_FORM", "`useStageClock` is not written in its accepted form",
                  statement.span, "write `const clock = useStageClock();`");
    }
}

} // namespace tessera::compiler::rules

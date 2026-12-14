// SPDX-License-Identifier: MIT

// The scoped list folds of the binding-read analysis (issue #1533): `list.map` and
// `list.reduce` read their list (and a reduce's initial value) in the outer scope and their
// value expression with the bindings as locals, so a predicate that reads a cell widens the
// read set exactly as a filter's does (issue #830), and a binding name never does. Split out
// of `binding_reads_expr.cpp` at the 500-line hard limit.

#include "binding_reads_collector.hpp"

#include <cstddef>

namespace tessera::compiler::codegen::internal {

void ReadCollector::add_list_map_reduce(const ir::Expr& expr) {
    const bool is_reduce = expr.kind == ir::ExprKind::ListReduce;
    if (expr.operands.size() != (is_reduce ? 3U : 2U)) {
        add(nullptr);
        return;
    }
    add(expr.operands[0].get());
    if (is_reduce) {
        // The initial value is read in the outer scope, as the evaluator evaluates it there.
        add(expr.operands[1].get());
    }
    const std::size_t value_index = is_reduce ? 2 : 1;
    const bool had_first = !expr.id.empty();
    if (had_first) {
        locals_.push_back(expr.id);
    }
    const bool had_second = !expr.id2.empty();
    if (had_second) {
        locals_.push_back(expr.id2);
    }
    add(expr.operands[value_index].get());
    if (had_second) {
        locals_.pop_back();
    }
    if (had_first) {
        locals_.pop_back();
    }
}

} // namespace tessera::compiler::codegen::internal

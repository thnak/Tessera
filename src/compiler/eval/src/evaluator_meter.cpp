// SPDX-License-Identifier: MIT

// The total work cap (work_meter.hpp, ADR-127): `eval` is the one entry of every recursive
// evaluation, so charging it there covers each expression kind, and the size of the value it
// returns covers the copies an evaluator with value semantics makes.

#include "tessera/compiler/eval/evaluator.hpp"

#include <cstddef>
#include <expected>
#include <string>
#include <utility>

namespace tessera::compiler::eval {
namespace {

// Bytes of text and list elements that cost about as much to copy as one evaluated node.
constexpr std::size_t kTextBytesPerUnit = 1024;
constexpr std::size_t kElementsPerUnit = 16;

// What copying `value` costs. Lists and strings are held by value and copied deep; every other
// aggregate is shared. The recursion follows list nesting, which a copy recurses through as well.
std::size_t copy_units(const Value& value) noexcept {
    if (const std::string* text = value.as_string()) {
        return text->size() / kTextBytesPerUnit;
    }
    const List* list = value.as_list();
    if (list == nullptr) {
        return 0;
    }
    std::size_t units = list->size() / kElementsPerUnit;
    for (const Value& item : *list) {
        units += copy_units(item);
    }
    return units;
}

std::unexpected<EvalError> spent() {
    return std::unexpected(EvalError{"TESSERA_IR_EVAL_BUDGET",
                                     "the evaluations ran more work than the total budget allows"});
}

} // namespace

std::expected<Value, EvalError> Evaluator::eval(const ir::Expr& expr, const Scope& scope,
                                                std::size_t depth) {
    if (meter_ == nullptr) {
        return eval_expr(expr, scope, depth);
    }
    meter_->note(1);
    if (meter_->spent()) {
        return spent();
    }
    auto value = eval_expr(expr, scope, depth);
    if (value) {
        note_copied(*value);
        if (meter_->spent()) {
            return spent();
        }
    }
    return value;
}

void Evaluator::note_copied(const Value& value) noexcept {
    if (meter_ != nullptr) {
        meter_->note(copy_units(value));
    }
}

Scope Evaluator::copy_scope(const Scope& scope) {
    if (meter_ != nullptr) {
        meter_->note(scope.size() / kElementsPerUnit);
        for (const auto& [name, value] : scope) {
            note_copied(value);
        }
    }
    return scope;
}

} // namespace tessera::compiler::eval

// SPDX-License-Identifier: MIT

// Template literal evaluation (ADR-140 section 3.3, #1798). A template is budgeted like a built-in:
// one step per part, and the accumulated text is checked against `max_value_bytes` before it
// grows. Split from evaluator.cpp at the source-size limit.

#include "operators.hpp"
#include "tessera/compiler/eval/evaluator.hpp"

#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::eval {

std::expected<Value, EvalError> Evaluator::eval_template(const ir::Expr& expr, const Scope& scope,
                                                         std::size_t depth) {
    std::string text;
    auto append = [&](std::string_view piece) -> std::expected<void, EvalError> {
        if (budget_.max_value_bytes != 0 && text.size() + piece.size() > budget_.max_value_bytes) {
            return std::unexpected(
                EvalError{"TESSERA_IR_EVAL_BUDGET",
                          "the template result would hold more bytes than the budget allows"});
        }
        text.append(piece);
        return {};
    };
    for (const ir::TemplatePart& part : expr.parts) {
        if (auto charged = charge_step(); !charged) {
            return std::unexpected(std::move(charged.error()));
        }
        if (!part.expr) {
            if (auto appended = append(part.text); !appended) {
                return std::unexpected(std::move(appended.error()));
            }
            continue;
        }
        auto value = eval(*part.expr, scope, depth + 1);
        if (!value) {
            return value;
        }
        auto piece = detail::template_text(*value);
        if (!piece) {
            return std::unexpected(std::move(piece.error()));
        }
        if (auto appended = append(*piece); !appended) {
            return std::unexpected(std::move(appended.error()));
        }
    }
    return Value::of_string(std::move(text));
}

} // namespace tessera::compiler::eval

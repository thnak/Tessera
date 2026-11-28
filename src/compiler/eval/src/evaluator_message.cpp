// SPDX-License-Identifier: MIT

// The `message` expression of the IR (docs/design/message-format.md section 5): the evaluator's
// half of a catalog read, which it cannot format itself (issue #1105).

#include "tessera/compiler/eval/evaluator.hpp"

#include <string>
#include <utility>
#include <vector>

namespace tessera::compiler::eval {

std::expected<Value, EvalError> Evaluator::eval_message(const ir::Expr& expr, const Scope& scope,
                                                        std::size_t depth) {
    std::vector<MessageArg> args;
    args.reserve(expr.fields.size());
    // The arguments are evaluated even with no resolver, so a malformed one is the same error in
    // every host and a modulo-by-zero diagnostic is reported once regardless of the catalog.
    for (const ir::RecordField& field : expr.fields) {
        if (!field.value) {
            return std::unexpected(EvalError{"TESSERA_IR_EVAL_MALFORMED",
                                             "message argument `" + field.name + "` has no value"});
        }
        auto value = eval(*field.value, scope, depth + 1);
        if (!value) {
            return value;
        }
        args.push_back(MessageArg{field.name, std::move(*value)});
    }
    if (message_resolver_ != nullptr) {
        if (std::optional<std::string> text =
                message_resolver_(message_resolver_context_, expr.id, args)) {
            return Value::of_string(std::move(*text));
        }
    }
    return Value::of_string(expr.id);
}

} // namespace tessera::compiler::eval

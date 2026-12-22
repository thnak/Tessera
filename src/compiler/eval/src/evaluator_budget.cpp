// SPDX-License-Identifier: MIT

// The store of a `set` and the opt-in budget (ADR-122 spike), split from evaluator.cpp, which is at
// the 500-line hard limit. With no budget installed the behavior is exactly the assignment the
// evaluator always made.

#include "operators.hpp"

#include <cstddef>
#include <string>
#include <utility>
#include <variant>

namespace tessera::compiler::eval {
namespace {

constexpr std::size_t kValueOverhead = 16;

// The bytes of `value`, counted recursively and stopping as soon as `limit` is passed, so checking
// costs at most the limit however large the value is.
std::size_t bytes_of(const Value& value, std::size_t limit) {
    std::size_t total = kValueOverhead;
    if (const std::string* text = value.as_string()) {
        return total + text->size();
    }
    if (const List* list = value.as_list()) {
        for (const Value& item : *list) {
            total += bytes_of(item, limit);
            if (total > limit) {
                return total;
            }
        }
        return total;
    }
    if (const Record* record = value.as_record()) {
        for (const RecordField& field : record->fields) {
            total += field.name.size() + bytes_of(field.value, limit);
            if (total > limit) {
                return total;
            }
        }
    }
    if (const MapValue* map = value.as_map()) {
        for (const auto& entry : map->entries) {
            total += entry.first.size() + bytes_of(entry.second, limit);
            if (total > limit) {
                return total;
            }
        }
    }
    if (const JsonValue* json = value.as_json()) {
        total += json->text.size();
        for (const Value& item : json->items) {
            total += bytes_of(item, limit);
            if (total > limit) {
                return total;
            }
        }
        for (const auto& member : json->members) {
            total += member.first.size() + bytes_of(member.second, limit);
            if (total > limit) {
                return total;
            }
        }
    }
    if (const TupleValue* tuple = value.as_tuple()) {
        for (const Value& item : tuple->elements) {
            total += bytes_of(item, limit);
            if (total > limit) {
                return total;
            }
        }
    }
    if (const FunctionValue* function = value.as_function()) {
        for (const std::string& param : function->params) {
            total += param.size();
        }
        for (const auto& [name, captured] : function->captured) {
            total += name.size() + bytes_of(captured, limit);
            if (total > limit) {
                return total;
            }
        }
    }
    if (const ElementValue* element = value.as_element()) {
        for (const auto& [name, captured] : element->captured) {
            total += name.size() + bytes_of(captured, limit);
            if (total > limit) {
                return total;
            }
        }
    }
    return total;
}

} // namespace

std::expected<void, EvalError> Evaluator::charge_step() {
    return charge_steps(1);
}

std::expected<void, EvalError> Evaluator::charge_steps(std::size_t count) {
    if (budget_.max_steps != 0 && count > budget_.max_steps) {
        steps_ = budget_.max_steps + 1;
        return std::unexpected(EvalError{"TESSERA_IR_EVAL_BUDGET",
                                         "the handler ran more steps than the budget allows"});
    }
    if (budget_.max_steps != 0 && steps_ > budget_.max_steps - count) {
        steps_ = budget_.max_steps + 1;
        return std::unexpected(EvalError{"TESSERA_IR_EVAL_BUDGET",
                                         "the handler ran more steps than the budget allows"});
    }
    steps_ += count;
    if (meter_ != nullptr) {
        meter_->note(count);
    }
    return {};
}

std::expected<void, EvalError> Evaluator::check_value_budget(std::string_view what,
                                                             const Value& value) {
    if (budget_.max_value_bytes != 0 &&
        detail::value_bytes(value, budget_.max_value_bytes) > budget_.max_value_bytes) {
        return std::unexpected(
            EvalError{"TESSERA_IR_EVAL_BUDGET",
                      "`" + std::string(what) + "` would hold more bytes than the budget allows"});
    }
    return {};
}

std::expected<void, EvalError> Evaluator::store(const ir::Action& action, Value& slot, Value value,
                                                Scope& scope) {
    if (auto charged = charge_step(); !charged) {
        return charged;
    }
    if (budget_.max_value_bytes != 0 &&
        detail::value_bytes(value, budget_.max_value_bytes) > budget_.max_value_bytes) {
        return std::unexpected(
            EvalError{"TESSERA_IR_EVAL_BUDGET",
                      "`" + action.target + "` would hold more bytes than the budget allows"});
    }
    // ADR-067 item 4: a transition-marked setter starts one before it assigns (#960).
    if (action.transition && pending_ != nullptr && !identical(slot, value)) {
        start_transition(action.target, scope);
    }
    // A `float` cell narrows to binary32 on every store (#1887 slice 3b).
    if (!binary32_.empty() && binary32_.contains(action.target)) {
        if (const double* number = value.as_float()) {
            value = Value::of_float(round_to_binary32(*number));
        }
    }
    // ADR-111 item 4: an empty map literal assigned to a map cell keeps the cell's element zero
    // (the declared type the preview seeded), so a later absent read still matches generated C++.
    if (const MapValue* previous = slot.as_map(); previous != nullptr && previous->zero) {
        if (const MapValue* next = value.as_map(); next != nullptr && !next->zero) {
            MapValue copy = *next;
            copy.zero = previous->zero;
            value = Value::of_map(std::move(copy));
        }
    }
    if (action.kind == ir::ActionKind::Set) {
        write_state(scope, action.target, std::move(value)); // commits when the handler ends
    } else {
        slot = std::move(value);
    }
    return {};
}

namespace detail {

std::size_t value_bytes(const Value& value, std::size_t limit) {
    return bytes_of(value, limit);
}

} // namespace detail

} // namespace tessera::compiler::eval

// SPDX-License-Identifier: MIT

// List concatenation, filter, sort, map/reduce, index and the handler loop (ADR-111 items 1 and
// 3, issue #1625, issue #1533), split from evaluator.cpp, which is at the 500-line hard limit.

#include "operators.hpp"
#include "tessera/compiler/eval/evaluator.hpp"

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::eval {
namespace {
std::unexpected<EvalError> bad(std::string code, std::string message) {
    return std::unexpected(EvalError{std::move(code), std::move(message)});
}

// One rank per orderable scalar kind, so `sort` accepts a list only when every element shares a
// kind (numbers mix `int` and `float`). Zero is "not orderable".
int sort_rank(const Value& value) {
    if (value.is_number()) {
        return 1;
    }
    if (value.as_string() != nullptr) {
        return 2;
    }
    if (value.as_bool() != nullptr) {
        return 3;
    }
    return 0;
}

// A bottom-up stable merge sort that propagates a comparator error. `std::stable_sort` cannot: a
// comparator that fails halfway leaves an inconsistent order, which is undefined behavior, and the
// evaluator runs arbitrary IR in the designer. Returns the comparator's first error.
template<typename T, typename Less>
std::expected<void, EvalError> stable_sort_items(std::vector<T>& values, Less less) {
    if (values.size() < 2) {
        return {};
    }
    std::vector<T> source = std::move(values);
    std::vector<T> target;
    target.reserve(source.size());
    for (std::size_t width = 1; width < source.size(); width *= 2) {
        target.clear();
        for (std::size_t start = 0; start < source.size(); start += 2 * width) {
            const std::size_t mid = std::min(start + width, source.size());
            const std::size_t end = std::min(start + 2 * width, source.size());
            std::size_t left = start;
            std::size_t right = mid;
            while (left < mid && right < end) {
                auto before = less(source[right], source[left]);
                if (!before) {
                    return std::unexpected(std::move(before.error()));
                }
                if (*before) {
                    target.push_back(std::move(source[right++]));
                } else {
                    target.push_back(std::move(source[left++]));
                }
            }
            while (left < mid) {
                target.push_back(std::move(source[left++]));
            }
            while (right < end) {
                target.push_back(std::move(source[right++]));
            }
        }
        source.swap(target);
    }
    values = std::move(source);
    return {};
}
} // namespace

std::expected<Value, EvalError> Evaluator::eval_list_concat(const ir::Expr& expr,
                                                            const Scope& scope, std::size_t depth) {
    List joined;
    for (const ir::ExprPtr& part : expr.operands) {
        if (!part) {
            return bad("TESSERA_IR_EVAL_MALFORMED", "a list concat part is missing");
        }
        auto value = eval(*part, scope, depth + 1);
        if (!value) {
            return value;
        }
        const List* items = value->as_list();
        if (items == nullptr) {
            return bad("TESSERA_IR_EVAL_TYPE",
                       "a spread needs a list, got " + std::string(type_name(*value)));
        }
        joined.insert(joined.end(), items->begin(), items->end());
    }
    return Value::of_list(std::move(joined));
}

std::expected<Value, EvalError> Evaluator::eval_list_sort(const ir::Expr& expr, const Scope& scope,
                                                          std::size_t depth) {
    // Issue #1625: `list.sort(...)`. Pure: the result is a new list and the source is not mutated.
    // `op` is the mode; the comparator forms bind names in their own scope, like a filter
    // predicate's item.
    if (expr.operands.empty() || expr.operands.size() > 2 || !expr.operands[0]) {
        return bad("TESSERA_IR_EVAL_MALFORMED",
                   "a list sort needs a list and at most one comparator");
    }
    auto list = eval(*expr.operands[0], scope, depth + 1);
    if (!list) {
        return list;
    }
    const List* items = list->as_list();
    if (items == nullptr) {
        return bad("TESSERA_IR_EVAL_TYPE",
                   "`sort` needs a list, got " + std::string(type_name(*list)));
    }
    List values = *items;
    if (expr.op == "default") {
        if (expr.operands.size() != 1) {
            return bad("TESSERA_IR_EVAL_MALFORMED", "a default list sort has no comparator");
        }
        int rank = 0;
        for (const Value& value : values) {
            const int value_rank = sort_rank(value);
            if (value_rank == 0) {
                return bad("TESSERA_IR_EVAL_TYPE",
                           "`sort` cannot order " + std::string(type_name(value)));
            }
            if (rank == 0) {
                rank = value_rank;
            } else if (rank != value_rank) {
                return bad("TESSERA_IR_EVAL_TYPE", "`sort` cannot order a list of mixed types");
            }
        }
        auto done = stable_sort_items(values, [](const Value& a, const Value& b) {
            const std::optional<int> order = detail::compare_order(a, b);
            return std::expected<bool, EvalError>(order.has_value() && *order < 0);
        });
        if (!done) {
            return std::unexpected(std::move(done.error()));
        }
        return Value::of_list(std::move(values));
    }
    if (expr.op == "key") {
        if (expr.id.empty() || expr.operands.size() != 2 || !expr.operands[1]) {
            return bad("TESSERA_IR_EVAL_MALFORMED", "a key list sort needs an item name and a key");
        }
        std::vector<std::pair<Value, Value>> decorated;
        decorated.reserve(values.size());
        int rank = 0;
        for (Value& item : values) {
            // One key evaluation is one budget step, as for a filter predicate (issue #1533).
            if (auto charged = charge_step(); !charged) {
                return std::unexpected(std::move(charged.error()));
            }
            Scope inner = copy_scope(scope);
            inner[expr.id] = item;
            auto key = eval(*expr.operands[1], inner, depth + 1);
            if (!key) {
                return key;
            }
            const int key_rank = sort_rank(*key);
            if (key_rank == 0) {
                return bad("TESSERA_IR_EVAL_TYPE",
                           "a `sortBy` key must be a scalar, got " + std::string(type_name(*key)));
            }
            if (rank == 0) {
                rank = key_rank;
            } else if (rank != key_rank) {
                return bad("TESSERA_IR_EVAL_TYPE", "`sortBy` keys must all have one type");
            }
            decorated.emplace_back(std::move(*key), std::move(item));
        }
        auto done = stable_sort_items(
            decorated, [](const std::pair<Value, Value>& a, const std::pair<Value, Value>& b) {
                const std::optional<int> order = detail::compare_order(a.first, b.first);
                return std::expected<bool, EvalError>(order.has_value() && *order < 0);
            });
        if (!done) {
            return std::unexpected(std::move(done.error()));
        }
        List sorted;
        sorted.reserve(decorated.size());
        for (auto& entry : decorated) {
            sorted.push_back(std::move(entry.second));
        }
        return Value::of_list(std::move(sorted));
    }
    if (expr.op == "less") {
        if (expr.id.empty() || expr.id2.empty() || expr.operands.size() != 2 || !expr.operands[1]) {
            return bad("TESSERA_IR_EVAL_MALFORMED",
                       "a less list sort needs two item names and a predicate");
        }
        auto done = stable_sort_items(
            values, [&](const Value& a, const Value& b) -> std::expected<bool, EvalError> {
                Scope inner = copy_scope(scope);
                inner[expr.id] = a;
                inner[expr.id2] = b;
                auto held = eval(*expr.operands[1], inner, depth + 1);
                if (!held) {
                    return std::unexpected(std::move(held.error()));
                }
                const bool* flag = held->as_bool();
                if (flag == nullptr) {
                    return bad("TESSERA_IR_EVAL_TYPE", "a `sort` comparator must be a bool, got " +
                                                           std::string(type_name(*held)));
                }
                return *flag;
            });
        if (!done) {
            return std::unexpected(std::move(done.error()));
        }
        return Value::of_list(std::move(values));
    }
    return bad("TESSERA_IR_EVAL_MALFORMED", "a list sort mode is `default`, `key` or `less`");
}

std::expected<Value, EvalError> Evaluator::eval_list_map(const ir::Expr& expr, const Scope& scope,
                                                         std::size_t depth) {
    // Issue #1533: `list.map(item => <value>)` in a value position. The element expression runs
    // once per element with the item (and the index, when the arrow names one) bound in a nested
    // scope, so it cannot see or write the outer one. One element evaluation is one budget step,
    // exactly as for a filter predicate; an error discards the partial list.
    if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1] || expr.id.empty() ||
        expr.id2 == expr.id) {
        return bad("TESSERA_IR_EVAL_MALFORMED",
                   "a list map needs a list, an item name and an element expression");
    }
    auto list = eval(*expr.operands[0], scope, depth + 1);
    if (!list) {
        return list;
    }
    const List* items = list->as_list();
    if (items == nullptr) {
        return bad("TESSERA_IR_EVAL_TYPE",
                   "`map` needs a list, got " + std::string(type_name(*list)));
    }
    List mapped;
    mapped.reserve(items->size());
    for (std::size_t index = 0; index < items->size(); ++index) {
        if (auto charged = charge_step(); !charged) {
            return std::unexpected(std::move(charged.error()));
        }
        Scope inner = copy_scope(scope);
        inner[expr.id] = (*items)[index];
        if (!expr.id2.empty()) {
            inner[expr.id2] = Value::of_int(static_cast<std::int32_t>(index));
        }
        auto value = eval(*expr.operands[1], inner, depth + 1);
        if (!value) {
            return value;
        }
        mapped.push_back(std::move(*value));
    }
    return Value::of_list(std::move(mapped));
}

std::expected<Value, EvalError> Evaluator::eval_list_reduce(const ir::Expr& expr,
                                                            const Scope& scope, std::size_t depth) {
    // Issue #1533: `list.reduce((acc, item) => <value>, init)`. The fold expression runs once per
    // element with the accumulator and the item bound in a nested scope; the initial value is
    // required (no JS no-init overload), so an empty list yields it. One element evaluation is
    // one budget step, exactly as for a filter predicate; an error discards the fold.
    if (expr.operands.size() != 3 || !expr.operands[0] || !expr.operands[1] || !expr.operands[2] ||
        expr.id.empty() || expr.id2.empty() || expr.id2 == expr.id) {
        return bad("TESSERA_IR_EVAL_MALFORMED",
                   "a list reduce needs a list, an accumulator name, an item name, an initial "
                   "value and a fold expression");
    }
    auto list = eval(*expr.operands[0], scope, depth + 1);
    if (!list) {
        return list;
    }
    const List* items = list->as_list();
    if (items == nullptr) {
        return bad("TESSERA_IR_EVAL_TYPE",
                   "`reduce` needs a list, got " + std::string(type_name(*list)));
    }
    auto acc = eval(*expr.operands[1], scope, depth + 1);
    if (!acc) {
        return acc;
    }
    for (const Value& item : *items) {
        if (auto charged = charge_step(); !charged) {
            return std::unexpected(std::move(charged.error()));
        }
        Scope inner = copy_scope(scope);
        inner[expr.id] = *acc;
        inner[expr.id2] = item;
        auto folded = eval(*expr.operands[2], inner, depth + 1);
        if (!folded) {
            return folded;
        }
        acc = std::move(*folded);
    }
    return acc;
}

std::expected<Value, EvalError>
Evaluator::eval_list_find_index(const ir::Expr& expr, const Scope& scope, std::size_t depth) {
    // Issue #1884: `list.findIndex(item[, index] => <bool>)`. The predicate runs once per element
    // in order until it returns true; the result is the zero-based index or -1. One evaluation is
    // one budget step, as for a filter predicate.
    if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1] || expr.id.empty() ||
        expr.id2 == expr.id) {
        return bad("TESSERA_IR_EVAL_MALFORMED",
                   "a list findIndex needs a list, an item name and a predicate");
    }
    auto list = eval(*expr.operands[0], scope, depth + 1);
    if (!list) {
        return list;
    }
    const List* items = list->as_list();
    if (items == nullptr) {
        return bad("TESSERA_IR_EVAL_TYPE",
                   "`findIndex` needs a list, got " + std::string(type_name(*list)));
    }
    for (std::size_t index = 0; index < items->size(); ++index) {
        if (auto charged = charge_step(); !charged) {
            return std::unexpected(std::move(charged.error()));
        }
        Scope inner = copy_scope(scope);
        inner[expr.id] = (*items)[index];
        if (!expr.id2.empty()) {
            inner[expr.id2] = Value::of_int(static_cast<std::int32_t>(index));
        }
        auto held = eval(*expr.operands[1], inner, depth + 1);
        if (!held) {
            return held;
        }
        const bool* flag = held->as_bool();
        if (flag == nullptr) {
            return bad("TESSERA_IR_EVAL_TYPE", "a `findIndex` predicate must be a bool, got " +
                                                   std::string(type_name(*held)));
        }
        if (*flag) {
            return Value::of_int(static_cast<std::int32_t>(index));
        }
    }
    return Value::of_int(-1);
}

std::expected<Value, EvalError> Evaluator::eval_list_index(const ir::Expr& expr, const Scope& scope,
                                                           std::size_t depth) {
    // Issue #1610 (ADR-134): `list[i]`. An index outside the list reads the fallback, which only
    // runs then (like a conditional's other branch); in range, the element and then the member
    // path.
    if (expr.operands.size() != 3 || !expr.operands[0] || !expr.operands[1] || !expr.operands[2]) {
        return bad("TESSERA_IR_EVAL_MALFORMED",
                   "a list index needs a list, an index and a fallback");
    }
    auto list = eval(*expr.operands[0], scope, depth + 1);
    if (!list) {
        return list;
    }
    const List* items = list->as_list();
    if (items == nullptr) {
        return bad("TESSERA_IR_EVAL_TYPE",
                   "an index reads a list, got " + std::string(type_name(*list)));
    }
    auto index = eval(*expr.operands[1], scope, depth + 1);
    if (!index) {
        return index;
    }
    const std::int32_t* at = index->as_int();
    if (at == nullptr) {
        return bad("TESSERA_IR_EVAL_TYPE",
                   "a list index must be an int, got " + std::string(type_name(*index)));
    }
    if (*at < 0 || static_cast<std::size_t>(*at) >= items->size()) {
        return eval(*expr.operands[2], scope, depth + 1);
    }
    Value value = (*items)[static_cast<std::size_t>(*at)];
    std::string_view path = expr.id;
    while (!path.empty()) {
        const std::size_t dot = path.find('.');
        const std::string name(path.substr(0, dot));
        const Record* record = value.as_record();
        const Value* member = record != nullptr ? record->find(name) : nullptr;
        if (member == nullptr) {
            return bad("TESSERA_IR_EVAL_UNKNOWN_REF", "a list element has no member `" + name +
                                                          "` (" + std::string(type_name(value)) +
                                                          ")");
        }
        value = *member;
        path = dot == std::string_view::npos ? std::string_view() : path.substr(dot + 1);
    }
    return value;
}

std::expected<void, EvalError> Evaluator::run_for_each(const ir::Action& action, Scope& scope,
                                                       Flow& flow) {
    flow = Flow::None;
    if (!action.value || action.item.empty()) {
        return bad("TESSERA_IR_EVAL_MALFORMED", "a `forEach` action needs a source and an item");
    }
    auto source = eval(*action.value, scope, 0);
    if (!source) {
        return std::unexpected(std::move(source.error()));
    }
    const List* items = source->as_list();
    if (items == nullptr) {
        return bad("TESSERA_IR_EVAL_TYPE",
                   "a loop needs a list, got " + std::string(type_name(*source)));
    }
    // The source is snapshotted before the body runs, as the generated loop copies a derived list
    // and a body that writes the list's own cell must not change what the loop walks.
    const List snapshot = *items;
    const auto outer = scope.find(action.item);
    std::optional<Value> shadowed;
    if (outer != scope.end()) {
        shadowed = outer->second;
    }
    std::expected<void, EvalError> result;
    for (const Value& item : snapshot) {
        if (auto charged = charge_step(); !charged) {
            result = std::move(charged);
            break;
        }
        scope[action.item] = item;
        // Issue #1533: the body runs through `run_flow`, so a jump ends the iteration. Break
        // leaves the loop, continue advances, return leaves both (reported in `flow`); the
        // iteration that ran was charged above, exactly as a body without a jump is.
        Flow body_flow = Flow::None;
        result = run_flow(action.then_actions, scope, body_flow);
        if (!result) {
            break;
        }
        if (body_flow == Flow::Break) {
            break;
        }
        if (body_flow == Flow::Return) {
            flow = Flow::Return;
            break;
        }
    }
    if (shadowed) {
        scope[action.item] = *shadowed;
    } else {
        scope.erase(action.item);
    }
    return result;
}

std::expected<Value, EvalError> Evaluator::eval_list_filter(const ir::Expr& expr,
                                                            const Scope& scope, std::size_t depth) {
    // ADR-066 item 3: `list.filter(item => <bool>)`. The predicate runs once per element with the
    // item name bound in a nested scope, so it cannot see or write the outer one. One element
    // evaluation is one budget step: a predicate over a large list is the unbounded run the
    // budget exists to stop, and the partial list is discarded with the error, never stored.
    if (expr.operands.size() != 2 || !expr.operands[0] || !expr.operands[1]) {
        return bad("TESSERA_IR_EVAL_MALFORMED", "a list filter needs a list and a predicate");
    }
    auto list = eval(*expr.operands[0], scope, depth + 1);
    if (!list) {
        return list;
    }
    const List* items = list->as_list();
    if (items == nullptr) {
        return bad("TESSERA_IR_EVAL_TYPE",
                   "`filter` needs a list, got " + std::string(type_name(*list)));
    }
    List kept;
    for (const Value& item : *items) {
        if (auto charged = charge_step(); !charged) {
            return std::unexpected(std::move(charged.error()));
        }
        Scope inner = copy_scope(scope);
        inner[expr.id] = item;
        auto held = eval(*expr.operands[1], inner, depth + 1);
        if (!held) {
            return held;
        }
        const bool* flag = held->as_bool();
        if (flag == nullptr) {
            return bad("TESSERA_IR_EVAL_TYPE",
                       "a `filter` predicate must be a bool, got " + std::string(type_name(*held)));
        }
        if (*flag) {
            kept.push_back(item);
        }
    }
    return Value::of_list(std::move(kept));
}

} // namespace tessera::compiler::eval

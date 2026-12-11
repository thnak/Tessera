// SPDX-License-Identifier: MIT

// List concatenation, list sort and the handler loop (ADR-111 items 1 and 3, issue #1625), split
// from evaluator.cpp, which is at the 500-line hard limit.

#include "tessera/compiler/eval/evaluator.hpp"

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>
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

// The total order of `list.sort` (issue #1625): numbers by value with NaN last, strings byte-wise
// (locale-independent), bool false < true. Null when the two values are not orderable together.
std::optional<int> compare_order(const Value& left, const Value& right) {
    if (left.is_number() && right.is_number()) {
        const double a = left.number();
        const double b = right.number();
        if (std::isnan(a) || std::isnan(b)) {
            if (std::isnan(a) && std::isnan(b)) {
                return 0;
            }
            return std::isnan(a) ? 1 : -1;
        }
        if (a < b) {
            return -1;
        }
        return b < a ? 1 : 0;
    }
    const std::string* left_text = left.as_string();
    const std::string* right_text = right.as_string();
    if (left_text != nullptr && right_text != nullptr) {
        const int order = left_text->compare(*right_text);
        return order < 0 ? -1 : (order > 0 ? 1 : 0);
    }
    const bool* left_flag = left.as_bool();
    const bool* right_flag = right.as_bool();
    if (left_flag != nullptr && right_flag != nullptr) {
        if (*left_flag == *right_flag) {
            return 0;
        }
        return *left_flag ? 1 : -1;
    }
    return std::nullopt;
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
            const std::optional<int> order = compare_order(a, b);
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
            Scope inner = scope;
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
                const std::optional<int> order = compare_order(a.first, b.first);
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
                Scope inner = scope;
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

std::expected<void, EvalError> Evaluator::run_for_each(const ir::Action& action, Scope& scope) {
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
        result = run(action.then_actions, scope);
        if (!result) {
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

} // namespace tessera::compiler::eval

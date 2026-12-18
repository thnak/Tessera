// SPDX-License-Identifier: MIT

// ADR-140 section 3.3 (#1798): callback-taking `Array` methods (`map`, `filter`, `find`,
// `findIndex`, `some`, `every`, `reduce`, `flatMap`, `sort`) and the sequence helpers `slice` and
// `Array.from`. Every callback runs through `Evaluator::apply_function`, so each element or
// comparison is one budget step and its body is itself budgeted; the receiver is never mutated.

#include "stdlib_internal.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::eval::detail {
namespace {

std::int64_t index_argument(const Value& value) {
    if (const std::int32_t* integer = value.as_int()) {
        return *integer;
    }
    if (const double* number = value.as_float(); number != nullptr && std::isfinite(*number)) {
        if (*number >= static_cast<double>(std::numeric_limits<std::int64_t>::max())) {
            return std::numeric_limits<std::int64_t>::max();
        }
        if (*number <= static_cast<double>(std::numeric_limits<std::int64_t>::min())) {
            return std::numeric_limits<std::int64_t>::min();
        }
        return static_cast<std::int64_t>(std::trunc(*number));
    }
    return std::numeric_limits<std::int64_t>::min();
}

std::expected<Value, EvalError> invoke_callback(Evaluator& evaluator, const Value& callback,
                                                std::span<const Value> natural, std::size_t depth,
                                                std::string_view name) {
    const FunctionValue* function = callback.as_function();
    if (function == nullptr) {
        return type_error(name, "a function callback");
    }
    std::vector<Value> passed(function->params.size(), Value::null());
    for (std::size_t i = 0; i < passed.size() && i < natural.size(); ++i) {
        passed[i] = natural[i];
    }
    return evaluator.apply_function(*function, passed, depth);
}

std::expected<bool, EvalError> invoke_predicate(Evaluator& evaluator, const Value& callback,
                                                const Value& item, std::int32_t index,
                                                std::size_t depth, std::string_view name) {
    const Value args[] = {item, Value::of_int(index)};
    auto result = invoke_callback(evaluator, callback, args, depth, name);
    if (!result) {
        return std::unexpected(std::move(result.error()));
    }
    const bool* flag = result->as_bool();
    if (flag == nullptr) {
        return fail("TESSERA_IR_EVAL_TYPE", "`" + std::string(name) +
                                                "` callback must return a bool, got " +
                                                std::string(type_name(*result)));
    }
    return *flag;
}

std::expected<Value, EvalError> map_like(Evaluator& evaluator, std::span<const Value> args,
                                         std::size_t depth, std::string_view name) {
    if (args.size() != 2) {
        return arity(name, "a list and a callback");
    }
    List owned;
    const List* items = list_view(args[0], owned);
    if (items == nullptr) {
        return type_error(name, "a list");
    }
    List out;
    out.reserve(items->size());
    for (std::size_t i = 0; i < items->size(); ++i) {
        const Value natural[] = {(*items)[i], Value::of_int(static_cast<std::int32_t>(i))};
        auto mapped = invoke_callback(evaluator, args[1], natural, depth, name);
        if (!mapped) {
            return std::unexpected(std::move(mapped.error()));
        }
        out.push_back(std::move(*mapped));
    }
    return Value::of_list(std::move(out));
}

std::expected<Value, EvalError> filter_like(Evaluator& evaluator, std::span<const Value> args,
                                            std::size_t depth, std::string_view name) {
    if (args.size() != 2) {
        return arity(name, "a list and a predicate");
    }
    List owned;
    const List* items = list_view(args[0], owned);
    if (items == nullptr) {
        return type_error(name, "a list");
    }
    List kept;
    for (std::size_t i = 0; i < items->size(); ++i) {
        auto keep = invoke_predicate(evaluator, args[1], (*items)[i], static_cast<std::int32_t>(i),
                                     depth, name);
        if (!keep) {
            return std::unexpected(std::move(keep.error()));
        }
        if (*keep) {
            kept.push_back((*items)[i]);
        }
    }
    return Value::of_list(std::move(kept));
}

std::expected<Value, EvalError> find_like(Evaluator& evaluator, std::span<const Value> args,
                                          std::size_t depth, bool index_only, bool from_end,
                                          std::string_view name) {
    if (args.size() != 2) {
        return arity(name, "a list and a predicate");
    }
    List owned;
    const List* items = list_view(args[0], owned);
    if (items == nullptr) {
        return type_error(name, "a list");
    }
    for (std::size_t step = 0; step < items->size(); ++step) {
        const std::size_t i = from_end ? items->size() - 1 - step : step;
        auto found = invoke_predicate(evaluator, args[1], (*items)[i], static_cast<std::int32_t>(i),
                                      depth, name);
        if (!found) {
            return std::unexpected(std::move(found.error()));
        }
        if (*found) {
            return index_only ? Value::of_int(static_cast<std::int32_t>(i)) : (*items)[i];
        }
    }
    return index_only ? Value::of_int(-1) : Value::null();
}

std::expected<Value, EvalError> for_each_like(Evaluator& evaluator, std::span<const Value> args,
                                              std::size_t depth) {
    if (args.size() != 2) {
        return arity("arrayForEach", "a list and a callback");
    }
    List owned;
    const List* items = list_view(args[0], owned);
    if (items == nullptr) {
        return type_error("arrayForEach", "a list");
    }
    for (std::size_t i = 0; i < items->size(); ++i) {
        const Value natural[] = {(*items)[i], Value::of_int(static_cast<std::int32_t>(i))};
        auto ignored = invoke_callback(evaluator, args[1], natural, depth, "arrayForEach");
        if (!ignored) {
            return std::unexpected(std::move(ignored.error()));
        }
    }
    return Value::null();
}

std::expected<Value, EvalError> reduce_right_like(Evaluator& evaluator, std::span<const Value> args,
                                                  std::size_t depth) {
    if (args.size() != 2 && args.size() != 3) {
        return arity("arrayReduceRight", "a list, a callback and an optional initial value");
    }
    List owned;
    const List* items = list_view(args[0], owned);
    if (items == nullptr) {
        return type_error("arrayReduceRight", "a list");
    }
    Value accumulator;
    std::size_t remaining = 0;
    if (args.size() == 3) {
        accumulator = args[2];
        remaining = items->size();
    } else {
        if (items->empty()) {
            return fail("TESSERA_IR_EVAL_TYPE",
                        "`arrayReduceRight` of an empty list needs an initial value");
        }
        accumulator = (*items)[items->size() - 1];
        remaining = items->size() - 1;
    }
    for (std::size_t count = 0; count < remaining; ++count) {
        const std::size_t index = remaining - 1 - count;
        const Value natural[] = {accumulator, (*items)[index],
                                 Value::of_int(static_cast<std::int32_t>(index))};
        auto folded = invoke_callback(evaluator, args[1], natural, depth, "arrayReduceRight");
        if (!folded) {
            return std::unexpected(std::move(folded.error()));
        }
        accumulator = std::move(*folded);
    }
    return accumulator;
}

std::expected<Value, EvalError> some_every(Evaluator& evaluator, std::span<const Value> args,
                                           std::size_t depth, bool every, std::string_view name) {
    if (args.size() != 2) {
        return arity(name, "a list and a predicate");
    }
    List owned;
    const List* items = list_view(args[0], owned);
    if (items == nullptr) {
        return type_error(name, "a list");
    }
    for (std::size_t i = 0; i < items->size(); ++i) {
        auto held = invoke_predicate(evaluator, args[1], (*items)[i], static_cast<std::int32_t>(i),
                                     depth, name);
        if (!held) {
            return std::unexpected(std::move(held.error()));
        }
        if (every ? !*held : *held) {
            return Value::of_bool(!every);
        }
    }
    return Value::of_bool(every);
}

std::expected<Value, EvalError> reduce_like(Evaluator& evaluator, std::span<const Value> args,
                                            std::size_t depth) {
    if (args.size() != 2 && args.size() != 3) {
        return arity("arrayReduce", "a list, a callback and an optional initial value");
    }
    List owned;
    const List* items = list_view(args[0], owned);
    if (items == nullptr) {
        return type_error("arrayReduce", "a list");
    }
    Value accumulator;
    std::size_t start = 0;
    if (args.size() == 3) {
        accumulator = args[2];
    } else {
        if (items->empty()) {
            return fail("TESSERA_IR_EVAL_TYPE",
                        "`arrayReduce` of an empty list needs an initial value");
        }
        accumulator = (*items)[0];
        start = 1;
    }
    for (std::size_t i = start; i < items->size(); ++i) {
        const Value natural[] = {accumulator, (*items)[i],
                                 Value::of_int(static_cast<std::int32_t>(i))};
        auto folded = invoke_callback(evaluator, args[1], natural, depth, "arrayReduce");
        if (!folded) {
            return std::unexpected(std::move(folded.error()));
        }
        accumulator = std::move(*folded);
    }
    return accumulator;
}

std::expected<Value, EvalError> flat_map_like(Evaluator& evaluator, std::span<const Value> args,
                                              std::size_t depth) {
    if (args.size() != 2) {
        return arity("arrayFlatMap", "a list and a callback");
    }
    List owned;
    const List* items = list_view(args[0], owned);
    if (items == nullptr) {
        return type_error("arrayFlatMap", "a list");
    }
    List out;
    for (std::size_t i = 0; i < items->size(); ++i) {
        const Value natural[] = {(*items)[i], Value::of_int(static_cast<std::int32_t>(i))};
        auto mapped = invoke_callback(evaluator, args[1], natural, depth, "arrayFlatMap");
        if (!mapped) {
            return std::unexpected(std::move(mapped.error()));
        }
        List part_owned;
        if (const List* part = list_view(*mapped, part_owned)) {
            out.insert(out.end(), part->begin(), part->end());
        } else {
            out.push_back(std::move(*mapped));
        }
    }
    return Value::of_list(std::move(out));
}

std::expected<Value, EvalError> sort_like(Evaluator& evaluator, std::span<const Value> args,
                                          std::size_t depth) {
    if (args.empty() || args.size() > 2) {
        return arity("arraySort", "a list and an optional comparator");
    }
    List owned;
    const List* items = list_view(args[0], owned);
    if (items == nullptr) {
        return type_error("arraySort", "a list");
    }
    List values = *items;
    if (values.size() < 2) {
        return Value::of_list(std::move(values));
    }
    const bool custom = args.size() == 2 && !args[1].is_null() && args[1].as_function() != nullptr;
    if (args.size() == 2 && !args[1].is_null() && !custom) {
        return type_error("arraySort", "a function comparator");
    }
    auto compare = [&](const Value& left, const Value& right) -> std::expected<int, EvalError> {
        if (!custom) {
            const std::optional<int> order = compare_order(left, right);
            if (!order) {
                return fail("TESSERA_IR_EVAL_TYPE", "`arraySort` cannot order " +
                                                        std::string(type_name(left)) + " with " +
                                                        std::string(type_name(right)));
            }
            return *order;
        }
        const Value natural[] = {left, right};
        auto result = invoke_callback(evaluator, args[1], natural, depth, "arraySort");
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        if (!result->is_number()) {
            return fail("TESSERA_IR_EVAL_TYPE",
                        "an `arraySort` comparator must return a number, got " +
                            std::string(type_name(*result)));
        }
        const double number = result->number();
        if (std::isnan(number) || number == 0.0) {
            return 0;
        }
        return number < 0.0 ? -1 : 1;
    };
    List source = std::move(values);
    List target;
    target.reserve(source.size());
    for (std::size_t width = 1; width < source.size(); width *= 2) {
        target.clear();
        for (std::size_t start = 0; start < source.size(); start += 2 * width) {
            const std::size_t mid = std::min(start + width, source.size());
            const std::size_t end = std::min(start + 2 * width, source.size());
            std::size_t left = start;
            std::size_t right = mid;
            while (left < mid && right < end) {
                auto order = compare(source[left], source[right]);
                if (!order) {
                    return std::unexpected(std::move(order.error()));
                }
                if (*order <= 0) {
                    target.push_back(std::move(source[left++]));
                } else {
                    target.push_back(std::move(source[right++]));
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
    return Value::of_list(std::move(source));
}

std::expected<Value, EvalError> slice_like(std::span<const Value> args) {
    if (args.empty() || args.size() > 3) {
        return arity("arraySlice", "a receiver and optional start and end indexes");
    }
    std::int64_t start = 0;
    bool has_end = false;
    std::int64_t end = 0;
    if (args.size() >= 2 && !args[1].is_null()) {
        if (!args[1].is_number()) {
            return type_error("arraySlice", "numeric bounds");
        }
        start = index_argument(args[1]);
    }
    if (args.size() == 3 && !args[2].is_null()) {
        if (!args[2].is_number()) {
            return type_error("arraySlice", "numeric bounds");
        }
        has_end = true;
        end = index_argument(args[2]);
    }
    if (const std::string* text = args[0].as_string()) {
        const auto size = static_cast<std::int64_t>(utf8_length(*text));
        if (start < 0) {
            start = std::max<std::int64_t>(0, size + start);
        }
        start = std::min(start, size);
        if (!has_end) {
            end = size;
        } else if (end < 0) {
            end = std::max<std::int64_t>(0, size + end);
        }
        end = std::clamp<std::int64_t>(end, 0, size);
        if (end <= start) {
            return Value::of_string(std::string());
        }
        const auto first = utf8_span(*text, static_cast<std::size_t>(start));
        const auto last = utf8_span(*text, static_cast<std::size_t>(end));
        if (!first || !last) {
            return Value::of_string(std::string());
        }
        return Value::of_string(text->substr(first->first, last->first - first->first));
    }
    List owned;
    const List* items = list_view(args[0], owned);
    if (items == nullptr) {
        return type_error("arraySlice", "a list or string");
    }
    const auto size = static_cast<std::int64_t>(items->size());
    if (start < 0) {
        start = std::max<std::int64_t>(0, size + start);
    }
    start = std::min(start, size);
    if (!has_end) {
        end = size;
    } else if (end < 0) {
        end = std::max<std::int64_t>(0, size + end);
    }
    end = std::clamp<std::int64_t>(end, 0, size);
    if (end <= start) {
        return Value::of_list({});
    }
    return Value::of_list(List(items->begin() + start, items->begin() + end));
}

std::expected<Value, EvalError> from_like(Evaluator& evaluator, std::span<const Value> args,
                                          std::size_t depth) {
    if (args.empty() || args.size() > 2) {
        return arity("arrayFrom", "a source and an optional map callback");
    }
    List out;
    List owned;
    if (const List* list = list_view(args[0], owned)) {
        out = *list;
    } else if (const std::string* text = args[0].as_string()) {
        const std::size_t size = utf8_length(*text);
        for (std::size_t i = 0; i < size; ++i) {
            const auto span = utf8_span(*text, i);
            if (!span) {
                break;
            }
            out.push_back(Value::of_string(text->substr(span->first, span->second)));
        }
    } else {
        return type_error("arrayFrom", "a list or string");
    }
    if (args.size() == 2) {
        List mapped;
        mapped.reserve(out.size());
        for (std::size_t i = 0; i < out.size(); ++i) {
            const Value natural[] = {out[i], Value::of_int(static_cast<std::int32_t>(i))};
            auto result = invoke_callback(evaluator, args[1], natural, depth, "arrayFrom");
            if (!result) {
                return std::unexpected(std::move(result.error()));
            }
            mapped.push_back(std::move(*result));
        }
        return Value::of_list(std::move(mapped));
    }
    return Value::of_list(std::move(out));
}

} // namespace

std::optional<std::expected<Value, EvalError>> call_collection_stdlib(Evaluator& evaluator,
                                                                      std::string_view name,
                                                                      std::span<const Value> args,
                                                                      std::size_t depth) {
    if (name == "arrayMap") {
        return map_like(evaluator, args, depth, name);
    }
    if (name == "arrayFilter") {
        return filter_like(evaluator, args, depth, name);
    }
    if (name == "arrayFind") {
        return find_like(evaluator, args, depth, false, false, name);
    }
    if (name == "arrayFindIndex") {
        return find_like(evaluator, args, depth, true, false, name);
    }
    if (name == "arrayFindLast") {
        return find_like(evaluator, args, depth, false, true, name);
    }
    if (name == "arrayFindLastIndex") {
        return find_like(evaluator, args, depth, true, true, name);
    }
    if (name == "arrayForEach") {
        return for_each_like(evaluator, args, depth);
    }
    if (name == "arrayReduceRight") {
        return reduce_right_like(evaluator, args, depth);
    }
    if (name == "arraySome") {
        return some_every(evaluator, args, depth, false, name);
    }
    if (name == "arrayEvery") {
        return some_every(evaluator, args, depth, true, name);
    }
    if (name == "arrayReduce") {
        return reduce_like(evaluator, args, depth);
    }
    if (name == "arrayFlatMap") {
        return flat_map_like(evaluator, args, depth);
    }
    if (name == "arraySort") {
        return sort_like(evaluator, args, depth);
    }
    if (name == "arraySlice") {
        return slice_like(args);
    }
    if (name == "arrayFrom") {
        return from_like(evaluator, args, depth);
    }
    return std::nullopt;
}

} // namespace tessera::compiler::eval::detail

// SPDX-License-Identifier: MIT

// ADR-140 section 3.3 (#1798): the Array and generic sequence operations of the interpreter
// standard library. Every call is total: a bad receiver or argument is TESSERA_IR_EVAL_TYPE, an
// out-of-range `with` is TESSERA_IR_EVAL_RANGE, and arrays are values, so `push`/`toSpliced`/`with`
// return new lists and never mutate their receiver.

#include "stdlib_internal.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::compiler::eval::detail {
namespace {

std::expected<Value, EvalError> at_index(const Value& receiver, std::int32_t raw_index) {
    if (const std::string* text = receiver.as_string()) {
        const std::int64_t size = static_cast<std::int64_t>(utf8_length(*text));
        std::int64_t index = raw_index;
        if (index < 0) {
            index += size;
        }
        if (index < 0 || index >= size) {
            return Value::null();
        }
        const auto span = utf8_span(*text, static_cast<std::size_t>(index));
        if (!span) {
            return Value::null();
        }
        return Value::of_string(text->substr(span->first, span->second));
    }
    List owned;
    const List* list = list_view(receiver, owned);
    if (list == nullptr) {
        return type_error("valueAt", "a list, tuple, JSON array or string");
    }
    std::int64_t index = raw_index;
    if (index < 0) {
        index += static_cast<std::int64_t>(list->size());
    }
    if (index < 0 || static_cast<std::size_t>(index) >= list->size()) {
        return Value::null();
    }
    return (*list)[static_cast<std::size_t>(index)];
}

std::expected<Value, EvalError> join_call(std::string_view name, std::span<const Value> args,
                                          std::size_t max_bytes) {
    if (args.empty() || args.size() > 2) {
        return arity(name, "a list and an optional separator");
    }
    List owned;
    const List* list = list_view(args[0], owned);
    if (list == nullptr) {
        return type_error(name, "a list");
    }
    std::string_view separator = ",";
    if (args.size() == 2) {
        if (args[1].as_string() == nullptr) {
            return type_error(name, "a string separator");
        }
        separator = *args[1].as_string();
    }
    std::string out;
    for (std::size_t i = 0; i < list->size(); ++i) {
        if (i != 0) {
            out.append(separator);
        }
        const Value& item = (*list)[i];
        if (!is_null_like(item)) {
            auto piece = string_from_value(item);
            if (!piece) {
                return std::unexpected(EvalError{piece.error().code, piece.error().message});
            }
            out.append(*piece);
        }
        if (auto fits = check_size(name, out.size() + 16, max_bytes); !fits) {
            return std::unexpected(std::move(fits.error()));
        }
    }
    return Value::of_string(std::move(out));
}

std::expected<Value, EvalError> index_of_call(std::string_view name, std::span<const Value> args,
                                              bool last) {
    if (args.size() < 2 || args.size() > 3) {
        return arity(name, "a receiver, a value and an optional from index");
    }
    std::int64_t from = -1;
    if (args.size() == 3) {
        if (args[2].as_int() == nullptr) {
            return type_error(name, "an int from index");
        }
        from = *args[2].as_int();
    }
    if (const std::string* text = args[0].as_string()) {
        const std::string* part = args[1].as_string();
        if (part == nullptr) {
            return type_error(name, "a string to search for");
        }
        const std::int64_t size = static_cast<std::int64_t>(text->size());
        std::int64_t search_from = from < 0 ? (from == -1 ? (last ? size : 0) : 0) : from;
        if (args.size() == 3 && from < 0) {
            search_from = std::max<std::int64_t>(0, size + from);
        }
        if (last && args.size() == 2) {
            search_from = size;
        }
        if (!last && args.size() == 2) {
            search_from = 0;
        }
        search_from = std::clamp<std::int64_t>(search_from, 0, size);
        if (!last) {
            const std::size_t found = text->find(*part, static_cast<std::size_t>(search_from));
            return Value::of_int(found == std::string::npos ? -1
                                                            : static_cast<std::int32_t>(found));
        }
        const std::size_t found = text->rfind(*part, static_cast<std::size_t>(search_from));
        if (found == std::string::npos) {
            return Value::of_int(-1);
        }
        return Value::of_int(static_cast<std::int32_t>(std::min<std::size_t>(found, 0x7FFFFFFFU)));
    }
    List owned;
    const List* list = list_view(args[0], owned);
    if (list == nullptr) {
        return type_error(name, "a list or string");
    }
    const std::int64_t size = static_cast<std::int64_t>(list->size());
    std::int64_t start = 0;
    if (args.size() == 3) {
        start = from < 0 ? std::max<std::int64_t>(0, size + from) : from;
    } else if (last) {
        start = size - 1;
    }
    if (last) {
        start = std::min<std::int64_t>(start, size - 1);
        for (std::int64_t i = start; i >= 0; --i) {
            if (values_same((*list)[static_cast<std::size_t>(i)], args[1])) {
                return Value::of_int(static_cast<std::int32_t>(i));
            }
        }
        return Value::of_int(-1);
    }
    for (std::int64_t i = std::max<std::int64_t>(0, start); i < size; ++i) {
        if (values_same((*list)[static_cast<std::size_t>(i)], args[1])) {
            return Value::of_int(static_cast<std::int32_t>(i));
        }
    }
    return Value::of_int(-1);
}

std::expected<Value, EvalError> concat_call(std::string_view name, std::span<const Value> args,
                                            std::size_t max_bytes) {
    if (args.empty()) {
        return arity(name, "a receiver and values");
    }
    if (const std::string* first = args[0].as_string()) {
        std::string out = *first;
        for (std::size_t i = 1; i < args.size(); ++i) {
            auto piece = string_from_value(args[i]);
            if (!piece) {
                return std::unexpected(EvalError{piece.error().code, piece.error().message});
            }
            out.append(*piece);
            if (auto fits = check_size(name, out.size() + 16, max_bytes); !fits) {
                return std::unexpected(std::move(fits.error()));
            }
        }
        return Value::of_string(std::move(out));
    }
    List owned;
    const List* first = list_view(args[0], owned);
    if (first == nullptr) {
        return type_error(name, "a list or string");
    }
    List out = *first;
    for (std::size_t i = 1; i < args.size(); ++i) {
        List part_owned;
        if (const List* part = list_view(args[i], part_owned)) {
            out.insert(out.end(), part->begin(), part->end());
        } else {
            out.push_back(args[i]);
        }
    }
    return Value::of_list(std::move(out));
}

std::expected<void, EvalError> flatten_into(const List& source, std::int32_t depth, List& out,
                                            std::size_t max_bytes) {
    for (const Value& item : source) {
        List owned;
        if (depth > 0 && list_view(item, owned) != nullptr) {
            const List* nested = list_view(item, owned);
            if (auto done = flatten_into(*nested, depth - 1, out, max_bytes); !done) {
                return done;
            }
        } else {
            out.push_back(item);
        }
        if (max_bytes != 0 && (out.size() * 16) > max_bytes) {
            return byte_budget("arrayFlat");
        }
    }
    return {};
}

std::expected<Value, EvalError> flat_call(std::span<const Value> args, std::size_t max_bytes) {
    if (args.empty() || args.size() > 2) {
        return arity("arrayFlat", "a list and an optional depth");
    }
    List owned;
    const List* list = list_view(args[0], owned);
    if (list == nullptr) {
        return type_error("arrayFlat", "a list");
    }
    std::int32_t depth = 1;
    if (args.size() == 2) {
        if (args[1].as_int() == nullptr) {
            return type_error("arrayFlat", "an int depth");
        }
        depth = *args[1].as_int();
    }
    depth = std::clamp<std::int32_t>(depth, 0, 64);
    List out;
    if (auto done = flatten_into(*list, depth, out, max_bytes); !done) {
        return std::unexpected(std::move(done.error()));
    }
    return Value::of_list(std::move(out));
}

std::expected<Value, EvalError> reversed_call(std::span<const Value> args) {
    if (args.size() != 1) {
        return arity("arrayReversed", "one list");
    }
    List owned;
    const List* list = list_view(args[0], owned);
    if (list == nullptr) {
        return type_error("arrayReversed", "a list");
    }
    List out(list->rbegin(), list->rend());
    return Value::of_list(std::move(out));
}

std::expected<Value, EvalError> to_spliced_call(std::span<const Value> args) {
    if (args.size() < 2) {
        return arity("arrayToSpliced", "a list, a start index and optional delete/item values");
    }
    List owned;
    const List* list = list_view(args[0], owned);
    if (list == nullptr) {
        return type_error("arrayToSpliced", "a list");
    }
    if (args[1].as_int() == nullptr) {
        return type_error("arrayToSpliced", "an int start index");
    }
    const auto size = static_cast<std::int64_t>(list->size());
    std::int64_t start = *args[1].as_int();
    if (start < 0) {
        start = std::max<std::int64_t>(0, size + start);
    }
    start = std::min(start, size);
    std::int64_t remove = size - start;
    if (args.size() >= 3) {
        if (args[2].as_int() == nullptr) {
            return type_error("arrayToSpliced", "an int delete count");
        }
        remove = std::clamp<std::int64_t>(*args[2].as_int(), 0, size - start);
    }
    const std::size_t at = static_cast<std::size_t>(start);
    const std::size_t drop = static_cast<std::size_t>(remove);
    List out;
    out.reserve(list->size() + (args.size() > 3 ? args.size() - 3 : 0));
    out.insert(out.end(), list->begin(), list->begin() + static_cast<std::ptrdiff_t>(at));
    for (std::size_t i = 3; i < args.size(); ++i) {
        out.push_back(args[i]);
    }
    out.insert(out.end(), list->begin() + static_cast<std::ptrdiff_t>(at + drop), list->end());
    return Value::of_list(std::move(out));
}

std::expected<Value, EvalError> with_call(std::span<const Value> args) {
    if (args.size() != 3) {
        return arity("arrayWith", "a list, an index and a value");
    }
    List owned;
    const List* list = list_view(args[0], owned);
    if (list == nullptr) {
        return type_error("arrayWith", "a list");
    }
    if (args[1].as_int() == nullptr) {
        return type_error("arrayWith", "an int index");
    }
    const auto size = static_cast<std::int64_t>(list->size());
    std::int64_t index = *args[1].as_int();
    if (index < 0) {
        index += size;
    }
    if (index < 0 || index >= size) {
        return fail("TESSERA_IR_EVAL_RANGE", "`arrayWith` index is outside the list");
    }
    List out = *list;
    out[static_cast<std::size_t>(index)] = args[2];
    return Value::of_list(std::move(out));
}

std::expected<Value, EvalError> push_call(std::span<const Value> args) {
    if (args.empty()) {
        return arity("arrayPush", "a list and optional values");
    }
    List owned;
    const List* list = list_view(args[0], owned);
    if (list == nullptr) {
        return type_error("arrayPush", "a list");
    }
    List out = *list;
    for (std::size_t i = 1; i < args.size(); ++i) {
        out.push_back(args[i]);
    }
    return Value::of_list(std::move(out));
}

} // namespace

bool is_array_stdlib_function(std::string_view name) noexcept {
    return name == "arrayJoin" || name == "valueAt" || name == "valueIndexOf" ||
           name == "valueLastIndexOf" || name == "valueConcat" || name == "arrayFlat" ||
           name == "arrayReversed" || name == "arrayToSpliced" || name == "arrayWith" ||
           name == "arrayPush" || name == "indexGet";
}

std::expected<StdlibOutcome, EvalError>
call_array_stdlib(std::string_view name, std::span<const Value> args, std::size_t max_bytes) {
    if (name == "arrayJoin") {
        auto joined = join_call(name, args, max_bytes);
        if (!joined) {
            return std::unexpected(std::move(joined.error()));
        }
        List owned;
        const List* list = list_view(args[0], owned);
        return StdlibOutcome{std::move(*joined), list != nullptr ? list->size() : 0};
    }
    if (name == "valueAt") {
        if (args.size() != 2) {
            return arity(name, "a receiver and an int index");
        }
        if (args[1].as_int() == nullptr) {
            return type_error(name, "an int index");
        }
        auto value = at_index(args[0], *args[1].as_int());
        if (!value) {
            return std::unexpected(std::move(value.error()));
        }
        return StdlibOutcome{std::move(*value), 0};
    }
    if (name == "indexGet") {
        if (args.size() != 2) {
            return arity(name, "a receiver and a key");
        }
        if (args[0].is_null()) {
            return StdlibOutcome{Value::null(), 0};
        }
        if (args[1].as_int() != nullptr) {
            auto value = at_index(args[0], *args[1].as_int());
            if (!value) {
                return std::unexpected(std::move(value.error()));
            }
            return StdlibOutcome{std::move(*value), 0};
        }
        const std::string* key = args[1].as_string();
        if (key == nullptr) {
            return type_error(name, "an int or string key");
        }
        if (const Record* record = args[0].as_record()) {
            if (const Value* member = record->find(*key)) {
                return StdlibOutcome{*member, 0};
            }
            return StdlibOutcome{Value::null(), 0};
        }
        if (is_json_object(args[0])) {
            if (const Value* member = args[0].as_json()->find(*key)) {
                return StdlibOutcome{*member, 0};
            }
            return StdlibOutcome{Value::null(), 0};
        }
        if (const MapValue* map = args[0].as_map()) {
            if (const Value* member = map->find(*key)) {
                return StdlibOutcome{*member, 0};
            }
            if (map->zero) {
                return StdlibOutcome{*map->zero, 0};
            }
            return StdlibOutcome{Value::null(), 0};
        }
        return type_error(name, "an object-like receiver for a string key");
    }
    if (name == "valueIndexOf" || name == "valueLastIndexOf") {
        auto found = index_of_call(name, args, name == "valueLastIndexOf");
        if (!found) {
            return std::unexpected(std::move(found.error()));
        }
        return StdlibOutcome{std::move(*found), 0};
    }
    if (name == "valueConcat") {
        auto result = concat_call(name, args, max_bytes);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return StdlibOutcome{std::move(*result), 0};
    }
    if (name == "arrayFlat") {
        auto result = flat_call(args, max_bytes);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return StdlibOutcome{std::move(*result),
                             args[0].as_list() != nullptr ? args[0].as_list()->size() : 0};
    }
    if (name == "arrayReversed") {
        auto result = reversed_call(args);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return StdlibOutcome{std::move(*result),
                             args[0].as_list() != nullptr ? args[0].as_list()->size() : 0};
    }
    if (name == "arrayToSpliced") {
        auto result = to_spliced_call(args);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return StdlibOutcome{std::move(*result),
                             args[0].as_list() != nullptr ? args[0].as_list()->size() : 0};
    }
    if (name == "arrayWith") {
        auto result = with_call(args);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return StdlibOutcome{std::move(*result),
                             args[0].as_list() != nullptr ? args[0].as_list()->size() : 0};
    }
    if (name == "arrayPush") {
        auto result = push_call(args);
        if (!result) {
            return std::unexpected(std::move(result.error()));
        }
        return StdlibOutcome{std::move(*result), args.size()};
    }
    return fail("TESSERA_IR_EVAL_FUNCTION",
                "`" + std::string(name) + "` is not an array standard-library function");
}

} // namespace tessera::compiler::eval::detail

// SPDX-License-Identifier: MIT

// The array methods of a mock script.

#include "mock/interpreter.hpp"
#include "mock/text.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace tessera::dev::mock {

using jsx::Expr;

std::size_t position(double index, std::size_t size) {
    if (std::isnan(index)) {
        return 0;
    }
    const double length = static_cast<double>(size);
    const double at = index < 0.0 ? length + std::trunc(index) : std::trunc(index);
    return static_cast<std::size_t>(std::clamp(at, 0.0, length));
}

Value Interpreter::array_method(const Expr& at, const std::shared_ptr<Array>& array,
                                const std::string& name, std::span<const Value> args) {
    std::vector<Value>& items = array->items;
    const std::size_t size = items.size();
    charge(at, 1 + size / 16);
    const auto grown = [&](std::size_t count) {
        if (count > kMaxItems) {
            fail(at, "an array is longer than 100000");
        }
    };
    if (name == "push" || name == "unshift") {
        grown(size + args.size());
        items.insert(name == "push" ? items.end() : items.begin(), args.begin(), args.end());
        return Value(static_cast<double>(items.size()));
    }
    if (name == "pop" || name == "shift") {
        if (items.empty()) {
            return {};
        }
        const auto taken = name == "pop" ? items.end() - 1 : items.begin();
        Value out = std::move(*taken);
        items.erase(taken);
        return out;
    }
    if (name == "slice" || name == "splice") {
        const std::size_t first = args.empty() ? 0 : position(to_number(at, args[0]), size);
        std::size_t last = size;
        if (args.size() > 1) {
            const double second = to_number(at, args[1]);
            last = name == "slice" ? std::max(first, position(second, size))
                                   : first + static_cast<std::size_t>(std::clamp(
                                                 second, 0.0, static_cast<double>(size - first)));
        }
        const auto begin = items.begin() + static_cast<std::ptrdiff_t>(first);
        const auto end = items.begin() + static_cast<std::ptrdiff_t>(last);
        auto out = make_array(std::vector<Value>(begin, end));
        if (name == "splice") {
            grown(size + args.size());
            const auto at_first = items.erase(begin, end);
            if (args.size() > 2) {
                items.insert(at_first, args.begin() + 2, args.end());
            }
        }
        return Value(std::move(out));
    }
    if (name == "concat") {
        auto out = make_array(items);
        for (const Value& part : args) {
            if (const Array* other = part.array()) {
                out->items.insert(out->items.end(), other->items.begin(), other->items.end());
            } else {
                out->items.push_back(part);
            }
            grown(out->items.size());
        }
        charge(at, out->items.size() / 16);
        return Value(std::move(out));
    }
    if (name == "includes" || name == "indexOf" || name == "lastIndexOf") {
        double found = -1.0;
        for (std::size_t i = 0; i < size; ++i) {
            if (strict_equal(items[i], arg(args, 0))) {
                found = static_cast<double>(i);
                if (name != "lastIndexOf") {
                    break;
                }
            }
        }
        return name == "includes" ? Value(found >= 0.0) : Value(found);
    }
    if (name == "join") {
        const std::string separator = args.empty() ? "," : to_text(at, args[0]);
        std::string out;
        for (std::size_t i = 0; i < size; ++i) {
            out += i != 0 ? separator : "";
            out += items[i].is_nullish() ? std::string() : to_text(at, items[i]);
            if (out.size() > kMaxText) {
                fail(at, "a string is longer than 1 MiB");
            }
        }
        return text_value(at, std::move(out));
    }
    if (name == "at") {
        double index = args.empty() ? 0.0 : std::trunc(to_number(at, args[0]));
        index += index < 0.0 ? static_cast<double>(size) : 0.0;
        return index >= 0.0 && index < static_cast<double>(size)
                   ? items[static_cast<std::size_t>(index)]
                   : Value();
    }
    if (name == "reverse") {
        std::ranges::reverse(items);
        return Value(array);
    }
    // A callback may change the array it walks, so each of these walks the items it started with.
    const std::vector<Value> start = items;
    const Value callback = arg(args, 0);
    const auto apply = [&](std::size_t index) {
        const std::array<Value, 3> passed{start[index], Value(static_cast<double>(index)),
                                          Value(array)};
        return invoke(at, callback, passed);
    };
    if (name == "sort") {
        std::vector<Value> sorted = start;
        const auto before = [&](const Value& a, const Value& b) {
            charge(at);
            if (args.empty()) {
                return to_text(at, a) < to_text(at, b);
            }
            const std::array<Value, 2> passed{a, b};
            return to_number(at, invoke(at, callback, passed)) < 0.0;
        };
        // An insertion point search per item: a comparator that lies cannot break the sort.
        std::vector<Value> out;
        out.reserve(sorted.size());
        for (Value& item : sorted) {
            std::size_t low = 0;
            std::size_t high = out.size();
            while (low < high) {
                const std::size_t middle = (low + high) / 2;
                if (before(item, out[middle])) {
                    high = middle;
                } else {
                    low = middle + 1;
                }
            }
            charge(at, (out.size() - low) / 64);
            out.insert(out.begin() + static_cast<std::ptrdiff_t>(low), std::move(item));
        }
        items = std::move(out);
        return Value(array);
    }
    if (!callback.is_callable()) {
        fail(at, "`." + name + "` is not an array method a mock has, or it needs a function");
    }
    if (name == "map" || name == "flatMap" || name == "filter") {
        auto out = make_array();
        for (std::size_t i = 0; i < start.size(); ++i) {
            Value result = apply(i);
            if (name == "filter") {
                if (truthy(result)) {
                    out->items.push_back(start[i]);
                }
            } else if (const Array* inner = result.array(); inner != nullptr && name == "flatMap") {
                out->items.insert(out->items.end(), inner->items.begin(), inner->items.end());
            } else {
                out->items.push_back(std::move(result));
            }
            grown(out->items.size());
        }
        return Value(std::move(out));
    }
    if (name == "forEach") {
        for (std::size_t i = 0; i < start.size(); ++i) {
            (void)apply(i);
        }
        return {};
    }
    if (name == "find" || name == "findIndex" || name == "some" || name == "every") {
        for (std::size_t i = 0; i < start.size(); ++i) {
            const bool hit = truthy(apply(i));
            if (name == "every") {
                if (!hit) {
                    return Value(false);
                }
            } else if (hit) {
                return name == "find"        ? start[i]
                       : name == "findIndex" ? Value(static_cast<double>(i))
                                             : Value(true);
            }
        }
        return name == "find"        ? Value()
               : name == "findIndex" ? Value(-1.0)
                                     : Value(name == "every");
    }
    if (name == "reduce") {
        std::size_t i = 0;
        Value total = arg(args, 1);
        if (args.size() < 2) {
            if (start.empty()) {
                fail(at, "`reduce` of an empty array needs an initial value");
            }
            total = start[i++];
        }
        for (; i < start.size(); ++i) {
            const std::array<Value, 3> passed{total, start[i], Value(static_cast<double>(i))};
            total = invoke(at, callback, passed);
        }
        return total;
    }
    fail(at, "`." + name + "` is not an array method a mock has");
}

} // namespace tessera::dev::mock

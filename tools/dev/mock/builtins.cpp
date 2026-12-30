// SPDX-License-Identifier: MIT

// The members, methods and global functions a mock script has. Anything else is a named error:
// a missing method must not read as `undefined` and change a screen silently.

#include "mock/interpreter.hpp"
#include "mock/text.hpp"
#include "tessera/harness/json_parse.hpp"
#include "tessera/harness/json_write.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>

namespace tessera::dev::mock {
namespace {

using jsx::Expr;

double parse_number(std::string_view text, bool whole_only) {
    const std::size_t first = text.find_first_not_of(kSpace);
    if (first == std::string_view::npos) {
        return whole_only ? 0.0 : std::nan("");
    }
    text = text.substr(first, text.find_last_not_of(kSpace) - first + 1);
    if (text.starts_with('+')) {
        text.remove_prefix(1);
    }
    double value = 0.0;
    const auto read = std::from_chars(text.data(), text.data() + text.size(), value);
    if (read.ec != std::errc{} || (whole_only && read.ptr != text.data() + text.size())) {
        return std::nan("");
    }
    return value;
}

} // namespace

Value Interpreter::member(const Expr& at, const Value& object, const std::string& name) {
    if (object.is_nullish()) {
        fail(at, "cannot read `" + name + "` of " + (object.is_undefined() ? "undefined" : "null"));
    }
    if (Object* members = object.object()) {
        return members->get(name);
    }
    if (const Array* array = object.array()) {
        if (name == "length") {
            return Value(static_cast<double>(array->items.size()));
        }
        std::size_t index = 0;
        const auto read = std::from_chars(name.data(), name.data() + name.size(), index);
        if (read.ec == std::errc{} && read.ptr == name.data() + name.size()) {
            return index < array->items.size() ? array->items[index] : Value();
        }
    }
    if (const std::string* text = object.string()) {
        const std::vector<std::string> points = characters(*text);
        charge(at, text->size() / 64);
        if (name == "length") {
            return Value(static_cast<double>(points.size()));
        }
        std::size_t index = 0;
        const auto read = std::from_chars(name.data(), name.data() + name.size(), index);
        if (read.ec == std::errc{} && read.ptr == name.data() + name.size()) {
            return index < points.size() ? Value(points[index]) : Value();
        }
    }
    if (const auto* space = std::get_if<Builtin>(&object.data)) {
        if (space->name == "Math" && name == "PI") {
            return Value(3.14159265358979323846);
        }
        return Value(Builtin{space->name + "." + name});
    }
    fail(at, "a " + std::string(type_of(object)) + " has no member `" + name + "` in a mock");
}

Value Interpreter::method(const Expr& at, const Value& object, const std::string& name,
                          std::span<const Value> args) {
    if (const Array* array = object.array(); array != nullptr) {
        return array_method(at, std::get<std::shared_ptr<Array>>(object.data), name, args);
    }
    if (const std::string* text = object.string()) {
        return string_method(at, *text, name, args);
    }
    if (const double* number = object.number()) {
        if (name == "toString") {
            return Value(number_text(*number));
        }
        if (name == "toFixed") {
            const double digits = args.empty() ? 0.0 : to_number(at, args[0]);
            if (!(digits >= 0.0 && digits <= 20.0) || !std::isfinite(*number) ||
                std::fabs(*number) >= 1e21) {
                fail(at, "`toFixed` takes 0 to 20 digits of a finite number below 1e21");
            }
            std::array<char, 64> buffer{};
            const auto done = std::to_chars(buffer.data(), buffer.data() + buffer.size(), *number,
                                            std::chars_format::fixed, static_cast<int>(digits));
            return Value(std::string(buffer.data(), done.ptr));
        }
    }
    const Value target = member(at, object, name);
    if (!target.is_callable()) {
        fail(at, "`" + name + "` is not a function a mock has");
    }
    return invoke(at, target, args);
}

Value Interpreter::builtin(const Expr& at, const std::string& name, std::span<const Value> args) {
    const Value first = arg(args, 0);
    if (name == "defineMock") {
        return first;
    }
    if (name == "ctx.random" || name == "Math.random") {
        if (random_ == nullptr) {
            fail(at, "no random source here");
        }
        return Value(random_->next());
    }
    if (name == "Math.min" || name == "Math.max") {
        const bool lower = name == "Math.min";
        double out = lower ? HUGE_VAL : -HUGE_VAL;
        for (const Value& value : args) {
            const double number = to_number(at, value);
            if (std::isnan(number)) {
                return Value(number);
            }
            out = lower ? std::min(out, number) : std::max(out, number);
        }
        return Value(out);
    }
    if (name.starts_with("Math.")) {
        const double x = to_number(at, first);
        const std::string_view function = std::string_view(name).substr(5);
        if (function == "floor") {
            return Value(std::floor(x));
        }
        if (function == "ceil") {
            return Value(std::ceil(x));
        }
        if (function == "round") {
            return Value(std::floor(x + 0.5));
        }
        if (function == "trunc") {
            return Value(std::trunc(x));
        }
        if (function == "abs") {
            return Value(std::fabs(x));
        }
        if (function == "sqrt") {
            return Value(std::sqrt(x));
        }
        if (function == "pow") {
            return Value(std::pow(x, to_number(at, arg(args, 1))));
        }
        if (function == "sign") {
            return Value(x > 0.0 ? 1.0 : x < 0.0 ? -1.0 : x);
        }
    }
    if (name == "String") {
        return args.empty() ? Value(std::string()) : text_value(at, to_text(at, first));
    }
    if (name == "Boolean") {
        return Value(truthy(first));
    }
    if (name == "Number") {
        if (const std::string* text = first.string()) {
            return Value(parse_number(*text, true));
        }
        return Value(args.empty() ? 0.0 : to_number(at, first));
    }
    if (name == "parseInt" || name == "Number.parseInt") {
        const double number = parse_number(to_text(at, first), false);
        return Value(std::isfinite(number) ? std::trunc(number) : std::nan(""));
    }
    if (name == "parseFloat" || name == "Number.parseFloat") {
        return Value(parse_number(to_text(at, first), false));
    }
    if (name == "isNaN") {
        return Value(std::isnan(to_number(at, first)));
    }
    if (name == "isFinite") {
        return Value(std::isfinite(to_number(at, first)));
    }
    if (name == "Number.isInteger" || name == "Number.isFinite") {
        const double* number = first.number();
        return Value(number != nullptr && std::isfinite(*number) &&
                     (name == "Number.isFinite" || std::trunc(*number) == *number));
    }
    if (name == "Error") {
        auto error = make_object();
        error->set("message", Value(args.empty() ? std::string() : to_text(at, first)));
        return Value(std::move(error));
    }
    if (name == "Array.isArray") {
        return Value(first.array() != nullptr);
    }
    if (name == "Array.from") {
        auto out = make_array();
        if (const Array* array = first.array()) {
            out->items = array->items;
        } else if (Object* object = first.object()) {
            const double length = to_number(at, object->get("length"));
            if (!(length >= 0.0 && length <= static_cast<double>(kMaxItems))) {
                fail(at, "`Array.from` takes a length of at most 100000");
            }
            out->items.resize(static_cast<std::size_t>(length));
        } else if (const std::string* text = first.string()) {
            for (std::string& point : characters(*text)) {
                out->items.emplace_back(std::move(point));
            }
        } else {
            fail(at, "`Array.from` takes an array, a string or `{ length }`");
        }
        charge(at, out->items.size());
        if (args.size() > 1) {
            for (std::size_t i = 0; i < out->items.size(); ++i) {
                const std::array<Value, 2> passed{out->items[i], Value(static_cast<double>(i))};
                out->items[i] = invoke(at, args[1], passed);
            }
        }
        return Value(std::move(out));
    }
    if (name == "Object.keys" || name == "Object.values" || name == "Object.entries") {
        auto out = make_array();
        const Object* object = first.object();
        if (object == nullptr) {
            fail(at, "`" + name + "` takes an object");
        }
        charge(at, object->members.size());
        for (const auto& [key, value] : object->members) {
            if (name == "Object.keys") {
                out->items.emplace_back(key);
            } else if (name == "Object.values") {
                out->items.push_back(value);
            } else {
                out->items.emplace_back(make_array({Value(key), value}));
            }
        }
        return Value(std::move(out));
    }
    if (name == "Object.assign") {
        Object* target = first.object();
        if (target == nullptr) {
            fail(at, "`Object.assign` writes into an object");
        }
        for (std::size_t i = 1; i < args.size(); ++i) {
            if (const Object* source = args[i].object()) {
                charge(at, source->members.size());
                const auto members = source->members;
                for (const auto& [key, value] : members) {
                    target->set(key, value);
                }
            }
        }
        return first;
    }
    if (name == "Object.fromEntries") {
        const Array* entries = first.array();
        if (entries == nullptr) {
            fail(at, "`Object.fromEntries` takes an array of pairs");
        }
        auto out = make_object();
        charge(at, entries->items.size());
        for (const Value& entry : entries->items) {
            const Array* pair = entry.array();
            if (pair == nullptr || pair->items.size() != 2) {
                fail(at, "`Object.fromEntries` takes an array of pairs");
            }
            out->set(key_of(at, pair->items[0]), pair->items[1]);
        }
        return Value(std::move(out));
    }
    if (name == "JSON.stringify") {
        const auto json = to_json(first);
        if (!json) {
            fail(at, json.error());
        }
        return text_value(at, tessera::harness::to_json(*json).value_or("null"));
    }
    if (name == "JSON.parse") {
        const std::string text = to_text(at, first);
        charge(at, text.size() / 16);
        const auto json = tessera::harness::parse_json(text);
        if (!json) {
            fail(at, "`JSON.parse`: the text is not JSON");
        }
        return from_json(*json);
    }
    fail(at, "`" + name + "` is not available in a mock");
}

} // namespace tessera::dev::mock

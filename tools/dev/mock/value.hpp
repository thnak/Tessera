// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/compiler/jsx/ast.hpp"
#include "tessera/harness/json_value.hpp"

#include <cstdint>
#include <expected>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

// The values a mock script works on: JavaScript's plain data, with arrays and objects shared by
// reference. Everything that leaves a mock (a response, `ctx.session`, a trace) is JSON.
namespace tessera::dev::mock {

struct Array;
struct Object;
struct Function;
struct Scope;

struct Undefined {};
struct Null {};
// A built-in by its dotted name (`Math`, `Math.max`, `defineMock`, `ctx.random`).
struct Builtin {
    std::string name;
};

struct Value {
    std::variant<Undefined, Null, bool, double, std::string, std::shared_ptr<Array>,
                 std::shared_ptr<Object>, std::shared_ptr<Function>, Builtin>
        data;

    Value() = default;
    Value(Null)
        : data(Null{}) {}
    Value(bool value)
        : data(value) {}
    Value(double value)
        : data(value) {}
    Value(std::string value)
        : data(std::move(value)) {}
    Value(Builtin value)
        : data(std::move(value)) {}
    Value(std::shared_ptr<Array> value)
        : data(std::move(value)) {}
    Value(std::shared_ptr<Object> value)
        : data(std::move(value)) {}
    Value(std::shared_ptr<Function> value)
        : data(std::move(value)) {}

    [[nodiscard]] bool is_undefined() const noexcept {
        return std::holds_alternative<Undefined>(data);
    }
    [[nodiscard]] bool is_nullish() const noexcept {
        return is_undefined() || std::holds_alternative<Null>(data);
    }
    [[nodiscard]] const std::string* string() const noexcept {
        return std::get_if<std::string>(&data);
    }
    [[nodiscard]] const double* number() const noexcept {
        return std::get_if<double>(&data);
    }
    [[nodiscard]] Array* array() const noexcept {
        const auto* held = std::get_if<std::shared_ptr<Array>>(&data);
        return held != nullptr ? held->get() : nullptr;
    }
    [[nodiscard]] Object* object() const noexcept {
        const auto* held = std::get_if<std::shared_ptr<Object>>(&data);
        return held != nullptr ? held->get() : nullptr;
    }
    [[nodiscard]] const Function* function() const noexcept {
        const auto* held = std::get_if<std::shared_ptr<Function>>(&data);
        return held != nullptr ? held->get() : nullptr;
    }
    [[nodiscard]] bool is_callable() const noexcept {
        return function() != nullptr || std::holds_alternative<Builtin>(data);
    }
};

struct Array {
    std::vector<Value> items;
};

struct Object {
    std::vector<std::pair<std::string, Value>> members; // insertion order

    [[nodiscard]] Value* find(std::string_view key) noexcept {
        for (auto& member : members) {
            if (member.first == key) {
                return &member.second;
            }
        }
        return nullptr;
    }
    [[nodiscard]] Value get(std::string_view key) {
        const Value* found = find(key);
        return found != nullptr ? *found : Value();
    }
    void set(std::string_view key, Value value) {
        if (Value* found = find(key)) {
            *found = std::move(value);
        } else {
            members.emplace_back(std::string(key), std::move(value));
        }
    }
    bool erase(std::string_view key);
};

struct Function {
    const compiler::jsx::Expr* arrow = nullptr; // owned by the parsed module
    std::shared_ptr<Scope> captured;
    bool from_call = false; // made while a handler ran: it may not outlive the call
};

[[nodiscard]] std::shared_ptr<Array> make_array(std::vector<Value> items = {});
[[nodiscard]] std::shared_ptr<Object> make_object();

[[nodiscard]] bool truthy(const Value& value);
[[nodiscard]] bool strict_equal(const Value& left, const Value& right);
// `object`, `number`, ... as `typeof` answers.
[[nodiscard]] std::string_view type_of(const Value& value);
// The shortest text of a number, as JavaScript prints it (`3`, `1.5`, `NaN`).
[[nodiscard]] std::string number_text(double value);

// `JSON.stringify`'s rules: an `undefined` member is left out and an `undefined` item is null.
// The error names what JSON cannot hold (a function, a non-finite number, a cycle).
[[nodiscard]] std::expected<tessera::harness::JsonValue, std::string> to_json(const Value& value);
[[nodiscard]] Value from_json(const tessera::harness::JsonValue& json);
// Object members sorted by key, no white space: the identity of a call's arguments.
[[nodiscard]] std::string canonical_json(const tessera::harness::JsonValue& json);

} // namespace tessera::dev::mock

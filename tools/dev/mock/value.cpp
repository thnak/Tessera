// SPDX-License-Identifier: MIT

#include "mock/value.hpp"
#include "tessera/harness/json_write.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>

namespace tessera::dev::mock {
namespace {

using Json = tessera::harness::JsonValue;

constexpr std::size_t kMaxDepth = 48;
constexpr std::size_t kMaxNodes = 100'000;
constexpr double kExact = 9007199254740992.0; // 2^53

struct Writer {
    std::size_t nodes = 0;

    std::expected<Json, std::string> write(const Value& value, std::size_t depth) {
        if (depth > kMaxDepth || ++nodes > kMaxNodes) {
            return std::unexpected(std::string("the value is too deep, too large or a cycle"));
        }
        if (value.is_nullish()) {
            return Json();
        }
        if (const bool* flag = std::get_if<bool>(&value.data)) {
            return Json::boolean(*flag);
        }
        if (const double* number = value.number()) {
            if (!std::isfinite(*number)) {
                return std::unexpected("`" + number_text(*number) + "` is not JSON");
            }
            if (std::trunc(*number) == *number && std::fabs(*number) < kExact) {
                return Json::integer(static_cast<std::int64_t>(*number));
            }
            return Json::number(*number);
        }
        if (const std::string* text = value.string()) {
            return Json::string(*text);
        }
        if (const Array* array = value.array()) {
            Json::Array out;
            for (const Value& item : array->items) {
                auto written = write(item, depth + 1);
                if (!written) {
                    return written;
                }
                out.push_back(std::move(*written));
            }
            return Json::array(std::move(out));
        }
        if (const Object* object = value.object()) {
            Json::Object out;
            for (const auto& [key, member] : object->members) {
                if (member.is_undefined()) {
                    continue;
                }
                auto written = write(member, depth + 1);
                if (!written) {
                    return written;
                }
                out.emplace_back(key, std::move(*written));
            }
            return Json::object(std::move(out));
        }
        return std::unexpected(std::string("a function is not JSON"));
    }
};

Json sorted(const Json& json) {
    if (const Json::Object* object = json.as_object()) {
        Json::Object out;
        for (const auto& [key, member] : *object) {
            out.emplace_back(key, sorted(member));
        }
        std::ranges::sort(out, {}, &Json::Member::first);
        return Json::object(std::move(out));
    }
    if (const Json::Array* array = json.as_array()) {
        Json::Array out;
        for (const Json& item : *array) {
            out.push_back(sorted(item));
        }
        return Json::array(std::move(out));
    }
    return json;
}

} // namespace

bool Object::erase(std::string_view key) {
    return std::erase_if(members, [key](const auto& member) { return member.first == key; }) != 0;
}

std::shared_ptr<Array> make_array(std::vector<Value> items) {
    auto array = std::make_shared<Array>();
    array->items = std::move(items);
    return array;
}

std::shared_ptr<Object> make_object() {
    return std::make_shared<Object>();
}

bool truthy(const Value& value) {
    if (value.is_nullish()) {
        return false;
    }
    if (const bool* flag = std::get_if<bool>(&value.data)) {
        return *flag;
    }
    if (const double* number = value.number()) {
        return *number != 0.0 && !std::isnan(*number);
    }
    const std::string* text = value.string();
    return text == nullptr || !text->empty();
}

bool strict_equal(const Value& left, const Value& right) {
    if (left.data.index() != right.data.index()) {
        return false;
    }
    if (left.is_nullish()) {
        return true;
    }
    if (const bool* flag = std::get_if<bool>(&left.data)) {
        return *flag == std::get<bool>(right.data);
    }
    if (const double* number = left.number()) {
        return *number == *right.number();
    }
    if (const std::string* text = left.string()) {
        return *text == *right.string();
    }
    if (const auto* builtin = std::get_if<Builtin>(&left.data)) {
        return builtin->name == std::get<Builtin>(right.data).name;
    }
    return left.array() == right.array() && left.object() == right.object() &&
           left.function() == right.function();
}

std::string_view type_of(const Value& value) {
    if (value.is_undefined()) {
        return "undefined";
    }
    if (std::holds_alternative<bool>(value.data)) {
        return "boolean";
    }
    if (value.number() != nullptr) {
        return "number";
    }
    if (value.string() != nullptr) {
        return "string";
    }
    return value.is_callable() ? "function" : "object";
}

std::string number_text(double value) {
    if (std::isnan(value)) {
        return "NaN";
    }
    if (std::isinf(value)) {
        return value > 0.0 ? "Infinity" : "-Infinity";
    }
    std::array<char, 32> buffer{};
    const bool whole = std::trunc(value) == value && std::fabs(value) < kExact;
    const auto done = whole ? std::to_chars(buffer.data(), buffer.data() + buffer.size(),
                                            static_cast<std::int64_t>(value))
                            : std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    return std::string(buffer.data(), done.ptr);
}

std::expected<Json, std::string> to_json(const Value& value) {
    Writer writer;
    return writer.write(value, 0);
}

Value from_json(const Json& json) {
    if (const auto flag = json.as_bool()) {
        return Value(*flag);
    }
    if (const auto number = json.as_number()) {
        return Value(*number);
    }
    if (const auto text = json.as_string()) {
        return Value(std::string(*text));
    }
    if (const Json::Array* array = json.as_array()) {
        auto out = make_array();
        for (const Json& item : *array) {
            out->items.push_back(from_json(item));
        }
        return Value(std::move(out));
    }
    if (const Json::Object* object = json.as_object()) {
        auto out = make_object();
        for (const auto& [key, member] : *object) {
            out->members.emplace_back(key, from_json(member));
        }
        return Value(std::move(out));
    }
    return Value(Null{});
}

std::string canonical_json(const Json& json) {
    return tessera::harness::to_json(sorted(json)).value_or("null");
}

} // namespace tessera::dev::mock

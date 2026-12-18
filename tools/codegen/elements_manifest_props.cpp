// SPDX-License-Identifier: MIT

// Prop, event and default-value parsing of the custom-element manifest (slice 6, spec section 3);
// see elements_manifest_internal.hpp. Every field is untrusted project input, so identifiers,
// types, default shapes and bounds are checked before any value reaches generated code.

#include "elements_manifest_internal.hpp"
#include "tessera/compiler/spelling.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

namespace tessera::compiler::codegen::cli::internal {
namespace {

namespace json = tessera::harness;

constexpr std::array<std::string_view, 12> kPropTypes = {"bool",  "int",     "float",  "string",
                                                         "color", "vec2",    "vec3",   "vec4",
                                                         "mat4",  "texture", "buffer", "node"};
constexpr std::array<std::string_view, 8> kPayloadScalars = {"bool", "int",  "float", "string",
                                                             "vec2", "vec3", "vec4",  "color"};
constexpr std::size_t kMaxDefaultBytes = 4096;

bool is_reserved_prop_name(std::string_view name) {
    if (name == "key" || name == "ref" || name == "className" || name == "style" || name == "id" ||
        name == "role" || name == "element" || name == "props" || name == "automationId") {
        return true;
    }
    return name.rfind("aria-", 0) == 0 || name.rfind("on", 0) == 0;
}

int hex_value(char c) {
    if (c >= '0' && c <= '9') {
        return c - '0';
    }
    if (c >= 'a' && c <= 'f') {
        return c - 'a' + 10;
    }
    if (c >= 'A' && c <= 'F') {
        return c - 'A' + 10;
    }
    return -1;
}

std::optional<std::array<float, 4>> parse_color_hex(std::string_view text) {
    if (text.empty() || text.front() != '#') {
        return std::nullopt;
    }
    const std::string_view digits = text.substr(1);
    std::array<int, 4> values{0, 0, 0, 255};
    if (digits.size() == 3 || digits.size() == 4) {
        for (std::size_t i = 0; i < digits.size(); ++i) {
            const int nibble = hex_value(digits[i]);
            if (nibble < 0) {
                return std::nullopt;
            }
            values[i] = nibble * 17;
        }
    } else if (digits.size() == 6 || digits.size() == 8) {
        for (std::size_t i = 0; i < digits.size() / 2; ++i) {
            const int high = hex_value(digits[i * 2]);
            const int low = hex_value(digits[i * 2 + 1]);
            if (high < 0 || low < 0) {
                return std::nullopt;
            }
            values[i] = high * 16 + low;
        }
    } else {
        return std::nullopt;
    }
    return std::array<float, 4>{
        static_cast<float>(values[0]) / 255.0F, static_cast<float>(values[1]) / 255.0F,
        static_cast<float>(values[2]) / 255.0F, static_cast<float>(values[3]) / 255.0F};
}

std::expected<std::vector<float>, ElementsError>
read_number_array(const json::JsonValue& value, std::size_t expected, const std::string& what) {
    if (!value.is_array() || value.as_array()->size() != expected) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_TYPE",
                 what + " must be an array of " + std::to_string(expected) + " numbers"));
    }
    std::vector<float> out;
    out.reserve(expected);
    for (const json::JsonValue& entry : *value.as_array()) {
        const std::optional<double> number = entry.as_number();
        if (!number) {
            return std::unexpected(
                fail("TESSERA_ELEMENT_MANIFEST_TYPE", what + " must be an array of numbers"));
        }
        out.push_back(static_cast<float>(*number));
    }
    return out;
}

std::string float_list(const std::vector<float>& values) {
    std::string out;
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (i != 0) {
            out += ", ";
        }
        out += cpp_float_literal(values[i]);
    }
    return out;
}

// Renders one JSON default into the C++ `PropertyValue` factory expression for `type`.
std::expected<std::string, ElementsError>
default_expression(const json::JsonValue& value, std::string_view type, const std::string& what) {
    const std::string prefix = "tessera::element::PropertyValue::";
    if (type == "bool") {
        const std::optional<bool> flag = value.as_bool();
        if (!flag) {
            return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_TYPE", what + " must be bool"));
        }
        return prefix + "boolean(" + (*flag ? "true" : "false") + ")";
    }
    if (type == "int") {
        const std::optional<std::int64_t> number = value.as_integer();
        if (!number) {
            return std::unexpected(
                fail("TESSERA_ELEMENT_MANIFEST_TYPE", what + " must be an integer"));
        }
        return prefix + "integer(static_cast<std::int64_t>(" + std::to_string(*number) + "LL))";
    }
    if (type == "float") {
        const std::optional<double> number = value.as_number();
        if (!number) {
            return std::unexpected(
                fail("TESSERA_ELEMENT_MANIFEST_TYPE", what + " must be a number"));
        }
        return prefix + "floating(" + cpp_double_literal(*number) + ")";
    }
    if (type == "string") {
        const std::optional<std::string_view> text = value.as_string();
        if (!text || text->size() > kMaxDefaultBytes) {
            return std::unexpected(
                fail("TESSERA_ELEMENT_MANIFEST_TYPE", what + " must be a bounded string"));
        }
        return prefix + "text(" + spelling::cpp_string_literal(*text) + ")";
    }
    if (type == "color") {
        const std::optional<std::string_view> text = value.as_string();
        const std::optional<std::array<float, 4>> color =
            text ? parse_color_hex(*text) : std::nullopt;
        if (!color) {
            return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_TYPE",
                                        what + " must be a `#rgb`, `#rgba`, `#rrggbb` or "
                                               "`#rrggbbaa` color string"));
        }
        const std::vector<float> channels(color->begin(), color->end());
        return prefix + "color(tessera::element::Vec4Value{" + float_list(channels) + "})";
    }
    if (type == "vec2" || type == "vec3" || type == "vec4") {
        const std::size_t count = type == "vec2" ? 2 : type == "vec3" ? 3 : 4;
        const std::string alias = "tessera::element::Vec" + std::to_string(count) + "Value";
        auto numbers = read_number_array(value, count, what);
        if (!numbers) {
            return std::unexpected(numbers.error());
        }
        return prefix + "vec" + std::to_string(count) + "(" + alias + "{" + float_list(*numbers) +
               "})";
    }
    if (type == "mat4") {
        auto numbers = read_number_array(value, 16, what);
        if (!numbers) {
            return std::unexpected(numbers.error());
        }
        return prefix + "mat4(tessera::element::Mat4Value{" + float_list(*numbers) + "})";
    }
    if (type == "texture" || type == "buffer" || type == "node") {
        const std::optional<std::int64_t> number = value.as_integer();
        if (!number || *number <= 0) {
            return std::unexpected(
                fail("TESSERA_ELEMENT_MANIFEST_TYPE", what + " must be a nonzero resource id"));
        }
        return prefix + "resource(static_cast<std::uint64_t>(" + std::to_string(*number) + "))";
    }
    return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_TYPE",
                                what + " uses unsupported prop type `" + std::string(type) + "`"));
}

std::expected<double, ElementsError>
optional_bound(const json::JsonValue& prop, std::string_view key, const std::string& where) {
    const json::JsonValue* value = prop.find(key);
    if (value == nullptr) {
        return 0.0;
    }
    const std::optional<double> number = value->as_number();
    if (!number) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_TYPE", where + ": prop `min`/`max` must be numbers"));
    }
    return *number;
}

// One prop's min/max: present only on float/int (spec section 3) and ordered min <= max.
std::expected<void, ElementsError> read_bounds(const json::JsonValue& prop, ElementProp& out,
                                               const std::string& where) {
    const bool has_min = prop.find("min") != nullptr;
    const bool has_max = prop.find("max") != nullptr;
    if (!has_min && !has_max) {
        return {};
    }
    if (out.type != "float" && out.type != "int") {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_TYPE",
                 where + ": prop `" + out.name + "` bounds apply to float and int props only"));
    }
    if (has_min) {
        auto value = optional_bound(prop, "min", where);
        if (!value) {
            return std::unexpected(value.error());
        }
        out.min_value = *value;
    }
    if (has_max) {
        auto value = optional_bound(prop, "max", where);
        if (!value) {
            return std::unexpected(value.error());
        }
        out.max_value = *value;
    }
    if (out.min_value && out.max_value && *out.min_value > *out.max_value) {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_TYPE",
                                    where + ": prop `" + out.name + "` has min greater than max"));
    }
    return {};
}

} // namespace

ElementsError fail(std::string code, std::string text) {
    return ElementsError{std::move(code), std::move(text)};
}

std::string_view type_name_only(std::string_view type) {
    if (type.ends_with("[]")) {
        type.remove_suffix(2);
    }
    return type;
}

bool is_payload_type(std::string_view type) {
    return std::ranges::find(kPayloadScalars, type_name_only(type)) != kPayloadScalars.end();
}

bool is_prop_type(std::string_view type) {
    return std::ranges::find(kPropTypes, type) != kPropTypes.end();
}

std::expected<std::string, ElementsError>
required_string(const json::JsonValue& object, std::string_view key, const std::string& where) {
    const json::JsonValue* value = object.find(key);
    if (value == nullptr || !value->is_string() || value->as_string()->empty()) {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                    where + ": `" + std::string(key) +
                                        "` is required and must be a non-empty string"));
    }
    return std::string(*value->as_string());
}

std::expected<std::string, ElementsError>
optional_string(const json::JsonValue& object, std::string_view key, const std::string& where) {
    const json::JsonValue* value = object.find(key);
    if (value == nullptr) {
        return std::string();
    }
    if (!value->is_string()) {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                    where + ": `" + std::string(key) + "` must be a string"));
    }
    return std::string(*value->as_string());
}

std::expected<bool, ElementsError> optional_bool(const json::JsonValue& object,
                                                 std::string_view key, const std::string& where,
                                                 bool fallback) {
    const json::JsonValue* value = object.find(key);
    if (value == nullptr) {
        return fallback;
    }
    const std::optional<bool> flag = value->as_bool();
    if (!flag) {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                    where + ": `" + std::string(key) + "` must be a boolean"));
    }
    return *flag;
}

std::optional<ElementsError> reject_unknown(const json::JsonValue& object,
                                            std::initializer_list<std::string_view> allowed,
                                            const std::string& where) {
    for (const auto& [key, value] : *object.as_object()) {
        (void)value;
        if (std::ranges::find(allowed, std::string_view(key)) == allowed.end()) {
            return fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", where + ": unknown field `" + key + "`");
        }
    }
    return std::nullopt;
}

std::expected<ElementProp, ElementsError> read_prop(const json::JsonValue& prop,
                                                    const std::string& where) {
    if (!prop.is_object()) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", where + ": a prop must be an object"));
    }
    if (std::optional<ElementsError> unknown =
            reject_unknown(prop, {"name", "type", "default", "min", "max"}, where)) {
        return std::unexpected(std::move(*unknown));
    }
    auto name = required_string(prop, "name", where);
    auto type = required_string(prop, "type", where);
    if (!name || !type) {
        return std::unexpected(!name ? name.error() : type.error());
    }
    if (!spelling::is_identifier(*name) || !is_prop_type(*type)) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_TYPE",
                 where + ": prop `" + *name + "` has an invalid name or the type `" + *type + "`"));
    }
    if (is_reserved_prop_name(*name)) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                 where + ": prop `" + *name + "` collides with a reserved element attribute"));
    }
    ElementProp out;
    out.name = *name;
    out.type = *type;
    out.required = prop.find("default") == nullptr;
    if (auto bounds = read_bounds(prop, out, where); !bounds) {
        return std::unexpected(bounds.error());
    }
    if (const json::JsonValue* def = prop.find("default")) {
        auto expression =
            default_expression(*def, out.type, where + ": prop `" + out.name + "` default");
        if (!expression) {
            return std::unexpected(expression.error());
        }
        out.default_cpp = std::move(*expression);
        if (out.type == "int" || out.type == "float") {
            const std::optional<double> numeric = def->as_number();
            if (numeric && ((out.min_value && *numeric < *out.min_value) ||
                            (out.max_value && *numeric > *out.max_value))) {
                return std::unexpected(
                    fail("TESSERA_ELEMENT_MANIFEST_TYPE",
                         where + ": prop `" + out.name + "` default is out of bounds"));
            }
        }
    }
    return out;
}

std::expected<ElementEvent, ElementsError> read_event(const json::JsonValue& node,
                                                      const std::string& where) {
    if (!node.is_object()) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", where + ": an event must be an object"));
    }
    if (std::optional<ElementsError> unknown = reject_unknown(node, {"name", "payload"}, where)) {
        return std::unexpected(std::move(*unknown));
    }
    auto name = required_string(node, "name", where);
    if (!name) {
        return std::unexpected(name.error());
    }
    ElementEvent event;
    event.name = *name;
    if (!spelling::is_identifier(event.name)) {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                    where + ": an event name must be an identifier"));
    }
    const json::JsonValue* payload = node.find("payload");
    if (payload == nullptr) {
        return event;
    }
    if (!payload->is_object()) {
        return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_SYNTAX",
                                    where + ": `payload` must be an object of field types"));
    }
    if (payload->size() > 64) {
        return std::unexpected(
            fail("TESSERA_ELEMENT_MANIFEST_SYNTAX", where + ": `payload` has too many fields"));
    }
    for (const auto& [field, type_node] : *payload->as_object()) {
        const std::optional<std::string_view> type = type_node.as_string();
        if (!type || !is_payload_type(*type) || !spelling::is_identifier(field)) {
            return std::unexpected(fail("TESSERA_ELEMENT_MANIFEST_TYPE",
                                        where + ": payload field `" + field +
                                            "` needs an identifier name and a scalar or vector "
                                            "type (or an array of one)"));
        }
        event.payload.emplace_back(field, std::string(*type));
    }
    return event;
}

std::string cpp_double_literal(double value) {
    std::array<char, 64> buffer{};
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    std::string text(buffer.data(), result.ptr);
    if (text.find_first_of(".eE") == std::string::npos) {
        text += ".0";
    }
    return text;
}

std::string cpp_float_literal(float value) {
    std::array<char, 64> buffer{};
    const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
    std::string text(buffer.data(), result.ptr);
    if (text.find_first_of(".eE") == std::string::npos) {
        text += ".0";
    }
    return text + "F";
}

} // namespace tessera::compiler::codegen::cli::internal

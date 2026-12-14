// SPDX-License-Identifier: MIT
//
// Property value kinds and factories; see property_value.hpp.

#include "tessera/element/property_value.hpp"

#include <array>
#include <utility>

namespace tessera::element {
namespace {

constexpr std::array<PropType, 12> kAllKinds = {PropType::Bool,   PropType::Int,   PropType::Float,
                                                 PropType::String, PropType::Color, PropType::Vec2,
                                                 PropType::Vec3,   PropType::Vec4,  PropType::Mat4,
                                                 PropType::Texture, PropType::Buffer, PropType::Node};

constexpr std::array<std::string_view, 12> kKindNames = {"bool",  "int",   "float", "string",
                                                         "color", "vec2",  "vec3",  "vec4",
                                                         "mat4",  "texture", "buffer", "node"};

} // namespace

std::string_view prop_type_name(PropType kind) {
    for (std::size_t index = 0; index < kAllKinds.size(); ++index) {
        if (kAllKinds[index] == kind) {
            return kKindNames[index];
        }
    }
    return {};
}

std::optional<PropType> prop_type_from_name(std::string_view name) {
    for (std::size_t index = 0; index < kKindNames.size(); ++index) {
        if (kKindNames[index] == name) {
            return kAllKinds[index];
        }
    }
    return std::nullopt;
}

PropertyValue PropertyValue::boolean(bool value) {
    return PropertyValue(Storage(value));
}

PropertyValue PropertyValue::integer(std::int64_t value) {
    return PropertyValue(Storage(value));
}

PropertyValue PropertyValue::floating(double value) {
    return PropertyValue(Storage(value));
}

PropertyValue PropertyValue::text(std::string value) {
    return PropertyValue(Storage(std::move(value)));
}

PropertyValue PropertyValue::color(Vec4Value value) {
    return PropertyValue(Storage(value));
}

PropertyValue PropertyValue::vec2(Vec2Value value) {
    return PropertyValue(Storage(value));
}

PropertyValue PropertyValue::vec3(Vec3Value value) {
    return PropertyValue(Storage(value));
}

PropertyValue PropertyValue::vec4(Vec4Value value) {
    return PropertyValue(Storage(value));
}

PropertyValue PropertyValue::mat4(Mat4Value value) {
    return PropertyValue(Storage(value));
}

PropertyValue PropertyValue::resource(std::uint64_t id) {
    return PropertyValue(Storage(id));
}

PropType PropertyValue::kind() const {
    switch (storage_.index()) {
    case 0:
        return PropType::Bool;
    case 1:
        return PropType::Int;
    case 2:
        return PropType::Float;
    case 3:
        return PropType::String;
    case 4:
        return PropType::Color;
    case 5:
        return PropType::Vec2;
    case 6:
        return PropType::Vec3;
    case 7:
        return PropType::Mat4;
    case 8:
        return PropType::Texture; // resources share one storage; the schema names the kind
    }
    return PropType::Texture;
}

std::optional<bool> PropertyValue::as_bool() const {
    if (const auto* value = std::get_if<bool>(&storage_)) {
        return *value;
    }
    return std::nullopt;
}

std::optional<std::int64_t> PropertyValue::as_int() const {
    if (const auto* value = std::get_if<std::int64_t>(&storage_)) {
        return *value;
    }
    return std::nullopt;
}

std::optional<double> PropertyValue::as_float() const {
    if (const auto* value = std::get_if<double>(&storage_)) {
        return *value;
    }
    return std::nullopt;
}

std::optional<std::string_view> PropertyValue::as_string() const {
    if (const auto* value = std::get_if<std::string>(&storage_)) {
        return std::string_view(*value);
    }
    return std::nullopt;
}

std::optional<Vec4Value> PropertyValue::as_color() const {
    if (const auto* value = std::get_if<Vec4Value>(&storage_)) {
        return *value;
    }
    return std::nullopt;
}

std::optional<Vec2Value> PropertyValue::as_vec2() const {
    if (const auto* value = std::get_if<Vec2Value>(&storage_)) {
        return *value;
    }
    return std::nullopt;
}

std::optional<Vec3Value> PropertyValue::as_vec3() const {
    if (const auto* value = std::get_if<Vec3Value>(&storage_)) {
        return *value;
    }
    return std::nullopt;
}

std::optional<Vec4Value> PropertyValue::as_vec4() const {
    if (const auto* value = std::get_if<Vec4Value>(&storage_)) {
        return *value;
    }
    return std::nullopt;
}

std::optional<Mat4Value> PropertyValue::as_mat4() const {
    if (const auto* value = std::get_if<Mat4Value>(&storage_)) {
        return *value;
    }
    return std::nullopt;
}

std::optional<std::uint64_t> PropertyValue::as_resource() const {
    if (const auto* value = std::get_if<std::uint64_t>(&storage_)) {
        return *value;
    }
    return std::nullopt;
}

PropertyValue PropertyValue::zero(PropType kind) {
    switch (kind) {
    case PropType::Bool:
        return boolean(false);
    case PropType::Int:
        return integer(0);
    case PropType::Float:
        return floating(0.0);
    case PropType::String:
        return text({});
    case PropType::Color:
        return color(Vec4Value{});
    case PropType::Vec2:
        return vec2(Vec2Value{});
    case PropType::Vec3:
        return vec3(Vec3Value{});
    case PropType::Vec4:
        return vec4(Vec4Value{});
    case PropType::Mat4:
        return mat4(Mat4Value{});
    case PropType::Texture:
    case PropType::Buffer:
    case PropType::Node:
        return resource(0);
    }
    return integer(0);
}

} // namespace tessera::element

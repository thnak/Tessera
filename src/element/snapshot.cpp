// SPDX-License-Identifier: MIT
//
// Deterministic snapshot text (spec section 11.5); see snapshot.hpp.

#include "tessera/element/snapshot.hpp"

#include <charconv>
#include <string>

namespace tessera::element {
namespace {

std::string float_text(double value) {
    char buffer[32];
    const auto result = std::to_chars(buffer, buffer + sizeof(buffer), value);
    if (result.ec == std::errc()) {
        return std::string(buffer, result.ptr);
    }
    return "0";
}

template <std::size_t Count>
std::string array_text(const std::array<float, Count>& values) {
    std::string out = "[";
    bool first = true;
    for (const float component : values) {
        if (!first) {
            out += ", ";
        }
        first = false;
        out += float_text(component);
    }
    out += "]";
    return out;
}

} // namespace

std::string_view element_state_name(ElementState state) {
    switch (state) {
    case ElementState::Detached:
        return "detached";
    case ElementState::Attached:
        return "attached";
    case ElementState::Parked:
        return "parked";
    case ElementState::Disabled:
        return "disabled";
    }
    return "unknown";
}

std::string snapshot_value_text(const PropertyValue& value) {
    switch (value.kind()) {
    case PropType::Bool:
        return value.as_bool().value_or(false) ? "true" : "false";
    case PropType::Int:
        return std::to_string(value.as_int().value_or(0));
    case PropType::Float:
        return float_text(value.as_float().value_or(0.0));
    case PropType::String:
        if (const auto text = value.as_string()) {
            return std::string(*text);
        }
        return {};
    case PropType::Color:
        return array_text(value.as_color().value_or(Vec4Value{}));
    case PropType::Vec2:
        return array_text(value.as_vec2().value_or(Vec2Value{}));
    case PropType::Vec3:
        return array_text(value.as_vec3().value_or(Vec3Value{}));
    case PropType::Vec4:
        return array_text(value.as_vec4().value_or(Vec4Value{}));
    case PropType::Mat4:
        return array_text(value.as_mat4().value_or(Mat4Value{}));
    case PropType::Texture:
    case PropType::Buffer:
    case PropType::Node:
        return "resource:" + std::to_string(value.as_resource().value_or(0));
    }
    return {};
}

} // namespace tessera::element

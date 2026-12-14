// SPDX-License-Identifier: MIT
//
// Typed bag storage and schema validation; see property_bag.hpp.

#include "tessera/element/property_bag.hpp"

#include <algorithm>
#include <utility>

namespace tessera::element {
namespace {

ui::boundary::Error fail(std::string code, std::string message) {
    ui::boundary::Error error;
    error.code = std::move(code);
    error.message = std::move(message);
    error.kind = ui::boundary::ErrorClass::Recoverable;
    return error;
}

bool is_resource_kind(PropType kind) {
    return kind == PropType::Texture || kind == PropType::Buffer || kind == PropType::Node;
}

// The value's schema kind for the resource storage: the schema names texture/buffer/node, the
// value carries only the id, so any resource kind matches any other at this layer.
bool kinds_match(PropType expected, const PropertyValue& value) {
    if (is_resource_kind(expected)) {
        return value.as_resource().has_value();
    }
    return value.kind() == expected;
}

double numeric_of(const PropertyValue& value) {
    if (const auto number = value.as_float()) {
        return *number;
    }
    if (const auto number = value.as_int()) {
        return static_cast<double>(*number);
    }
    return 0.0;
}

} // namespace

void PropertyBag::set(std::string name, PropertyValue value) {
    for (auto& [existing, stored] : entries_) {
        if (existing == name) {
            stored = std::move(value);
            return;
        }
    }
    entries_.emplace_back(std::move(name), std::move(value));
}

void PropertyBag::set_bool(std::string_view name, bool value) {
    set(std::string(name), PropertyValue::boolean(value));
}

void PropertyBag::set_int(std::string_view name, std::int64_t value) {
    set(std::string(name), PropertyValue::integer(value));
}

void PropertyBag::set_float(std::string_view name, double value) {
    set(std::string(name), PropertyValue::floating(value));
}

void PropertyBag::set_string(std::string_view name, std::string value) {
    set(std::string(name), PropertyValue::text(std::move(value)));
}

void PropertyBag::set_color(std::string_view name, Vec4Value value) {
    set(std::string(name), PropertyValue::color(value));
}

void PropertyBag::set_vec2(std::string_view name, Vec2Value value) {
    set(std::string(name), PropertyValue::vec2(value));
}

void PropertyBag::set_vec3(std::string_view name, Vec3Value value) {
    set(std::string(name), PropertyValue::vec3(value));
}

void PropertyBag::set_vec4(std::string_view name, Vec4Value value) {
    set(std::string(name), PropertyValue::vec4(value));
}

void PropertyBag::set_mat4(std::string_view name, Mat4Value value) {
    set(std::string(name), PropertyValue::mat4(value));
}

void PropertyBag::set_resource(std::string_view name, std::uint64_t id) {
    set(std::string(name), PropertyValue::resource(id));
}

const PropertyValue* PropertyBag::find(std::string_view name) const {
    for (const auto& [key, value] : entries_) {
        if (key == name) {
            return &value;
        }
    }
    return nullptr;
}

bool PropertyBag::contains(std::string_view name) const {
    return find(name) != nullptr;
}

bool PropertyBag::get_bool(std::string_view name) const {
    const PropertyValue* value = find(name);
    return (value != nullptr && value->as_bool().value_or(false));
}

std::int64_t PropertyBag::get_int(std::string_view name) const {
    const PropertyValue* value = find(name);
    return value != nullptr ? value->as_int().value_or(0) : 0;
}

double PropertyBag::get_float(std::string_view name) const {
    const PropertyValue* value = find(name);
    if (value == nullptr) {
        return 0.0;
    }
    if (const auto number = value->as_float()) {
        return *number;
    }
    if (const auto number = value->as_int()) {
        return static_cast<double>(*number);
    }
    return 0.0;
}

std::string PropertyBag::get_string(std::string_view name) const {
    const PropertyValue* value = find(name);
    if (value == nullptr) {
        return {};
    }
    if (const auto text = value->as_string()) {
        return std::string(*text);
    }
    return {};
}

Vec4Value PropertyBag::get_color(std::string_view name) const {
    const PropertyValue* value = find(name);
    return value != nullptr ? value->as_color().value_or(Vec4Value{}) : Vec4Value{};
}

Vec4Value PropertyBag::get_vec4(std::string_view name) const {
    const PropertyValue* value = find(name);
    return value != nullptr ? value->as_vec4().value_or(Vec4Value{}) : Vec4Value{};
}

Vec3Value PropertyBag::get_vec3(std::string_view name) const {
    const PropertyValue* value = find(name);
    return value != nullptr ? value->as_vec3().value_or(Vec3Value{}) : Vec3Value{};
}

Vec2Value PropertyBag::get_vec2(std::string_view name) const {
    const PropertyValue* value = find(name);
    return value != nullptr ? value->as_vec2().value_or(Vec2Value{}) : Vec2Value{};
}

Mat4Value PropertyBag::get_mat4(std::string_view name) const {
    const PropertyValue* value = find(name);
    return value != nullptr ? value->as_mat4().value_or(Mat4Value{}) : Mat4Value{};
}

std::uint64_t PropertyBag::get_resource(std::string_view name) const {
    const PropertyValue* value = find(name);
    return value != nullptr ? value->as_resource().value_or(0) : 0;
}

std::expected<void, ui::boundary::Error>
PropertyBag::validate(const ElementManifest& manifest) const {
    for (const auto& [name, value] : entries_) {
        const PropSchema* schema = manifest.find_prop(name);
        if (schema == nullptr) {
            return std::unexpected(fail("TESSERA_ELEMENT_PROP_UNKNOWN",
                                        "element `" + manifest.id + "`: unknown prop `" + name +
                                            "`"));
        }
        if (!kinds_match(schema->type, value)) {
            return std::unexpected(
                fail("TESSERA_ELEMENT_PROP_TYPE",
                     "element `" + manifest.id + "`: prop `" + name + "` has type `" +
                         std::string(prop_type_name(value.kind())) + "`, expected `" +
                         std::string(prop_type_name(schema->type)) + "`"));
        }
        if (is_resource_kind(schema->type) && value.as_resource().value_or(0) == 0) {
            return std::unexpected(fail("TESSERA_ELEMENT_PROP_TYPE",
                                        "element `" + manifest.id + "`: prop `" + name +
                                            "` resource id must be nonzero"));
        }
        if (schema->type == PropType::Float || schema->type == PropType::Int) {
            const double numeric = numeric_of(value);
            if ((schema->min_value && numeric < *schema->min_value) ||
                (schema->max_value && numeric > *schema->max_value)) {
                return std::unexpected(
                    fail("TESSERA_ELEMENT_PROP_RANGE",
                         "element `" + manifest.id + "`: prop `" + name +
                             "` is outside its declared range"));
            }
        }
    }
    for (const PropSchema& schema : manifest.props) {
        if (schema.required() && !contains(schema.name)) {
            return std::unexpected(fail("TESSERA_ELEMENT_PROP_MISSING",
                                        "element `" + manifest.id + "`: required prop `" +
                                            schema.name + "` is missing"));
        }
    }
    return {};
}

void PropertyBag::complete_with_defaults(const ElementManifest& manifest) {
    for (const PropSchema& schema : manifest.props) {
        if (!contains(schema.name) && schema.default_value) {
            entries_.emplace_back(schema.name, *schema.default_value);
        }
    }
}

} // namespace tessera::element

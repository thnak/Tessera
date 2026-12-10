// SPDX-License-Identifier: MIT

#include "tessera/stage/catalog.hpp"

#include <array>
#include <cstdio>

namespace tessera::stage {

namespace {

const char* type_name(PropType t) noexcept {
    switch (t) {
    case PropType::number:
        return "number";
    case PropType::boolean:
        return "boolean";
    case PropType::vec2:
        return "vec2";
    case PropType::vec3:
        return "vec3";
    case PropType::vec4:
        return "vec4";
    case PropType::quaternion:
        return "quaternion";
    case PropType::color:
        return "color";
    case PropType::enumeration:
        return "enum";
    case PropType::text:
        return "text";
    case PropType::tier:
        return "tier";
    }
    return "number";
}

const char* role_name(ElementRole r) noexcept {
    switch (r) {
    case ElementRole::root:
        return "root";
    case ElementRole::object:
        return "object";
    case ElementRole::geometry:
        return "geometry";
    case ElementRole::material:
        return "material";
    case ElementRole::light:
        return "light";
    case ElementRole::camera:
        return "camera";
    case ElementRole::gate:
        return "gate";
    }
    return "object";
}

bool is_object_like(ElementRole r) noexcept {
    return r == ElementRole::object || r == ElementRole::light || r == ElementRole::camera;
}

void number(std::string& out, double v) {
    std::array<char, 40> buf{};
    const int n = std::snprintf(buf.data(), buf.size(), "%g", v);
    out.append(buf.data(), n > 0 ? static_cast<std::size_t>(n) : 0);
}

void quoted(std::string& out, std::string_view s) {
    out += '"';
    out += s;
    out += '"';
}

} // namespace

const ElementSpec* find_element(std::string_view id) noexcept {
    for (const ElementSpec& e : catalog_elements()) {
        if (e.id == id) {
            return &e;
        }
    }
    return nullptr;
}

const PropSpec* find_prop(const ElementSpec& element, std::string_view name) noexcept {
    for (const PropSpec& p : element.props) {
        if (p.name == name) {
            return &p;
        }
    }
    return nullptr;
}

bool child_allowed(const ElementSpec& parent, const ElementSpec& child) noexcept {
    std::string_view rest = parent.children;
    while (!rest.empty()) {
        const std::size_t comma = rest.find(',');
        const std::string_view item = rest.substr(0, comma);
        if (item == child.id || (item == "*object" && is_object_like(child.role))) {
            return true;
        }
        if (comma == std::string_view::npos) {
            break;
        }
        rest.remove_prefix(comma + 1);
    }
    return false;
}

std::string catalog_json() {
    std::string out = "{\n  \"version\": ";
    number(out, kCatalogVersion);
    out += ",\n  \"elements\": [\n";
    const auto elements = catalog_elements();
    for (std::size_t i = 0; i < elements.size(); ++i) {
        const ElementSpec& e = elements[i];
        out += "    {\n      \"id\": ";
        quoted(out, e.id);
        out += ",\n      \"role\": ";
        quoted(out, role_name(e.role));
        out += ",\n      \"children\": ";
        quoted(out, e.children);
        out += ",\n      \"cost\": ";
        quoted(out, e.cost);
        out += ",\n      \"props\": [";
        for (std::size_t j = 0; j < e.props.size(); ++j) {
            const PropSpec& p = e.props[j];
            out += j == 0 ? "\n" : ",\n";
            out += "        {\"name\": ";
            quoted(out, p.name);
            out += ", \"type\": ";
            quoted(out, type_name(p.type));
            out += ", \"min\": ";
            number(out, p.min);
            out += ", \"max\": ";
            number(out, p.max);
            out += ", \"default\": ";
            quoted(out, p.default_value);
            out += ", \"tier\": ";
            quoted(out, tier_name(p.effective_tier));
            out += ", \"required\": ";
            out += p.required ? "true" : "false";
            out += '}';
        }
        out += e.props.empty() ? "]\n    }" : "\n      ]\n    }";
        out += i + 1 < elements.size() ? ",\n" : "\n";
    }
    out += "  ]\n}\n";
    return out;
}

} // namespace tessera::stage

// SPDX-License-Identifier: MIT

#include "builder_internal.hpp"

#include <cstddef>

namespace tessera::stage {
namespace {

[[nodiscard]] std::size_t component_count(PropType type) noexcept {
    switch (type) {
    case PropType::vec2:
        return 2;
    case PropType::vec3:
        return 3;
    case PropType::vec4:
    case PropType::quaternion:
        return 4;
    default:
        return 1;
    }
}

// The scene field a clock driven prop writes; false when the prop cannot be driven.
[[nodiscard]] bool frame_field(std::string_view element, std::string_view prop,
                               Field& out) noexcept {
    if (prop == "position") {
        out = Field::position;
    } else if (prop == "rotation") {
        out = Field::rotation;
    } else if (prop == "quaternion") {
        out = Field::quaternion;
    } else if (prop == "scale") {
        out = Field::scale;
    } else if (prop == "visible") {
        out = Field::visible;
    } else if (prop == "intensity" && element.ends_with("Light")) {
        out = Field::intensity;
    } else if (prop == "metalness") {
        out = Field::metalness;
    } else if (prop == "roughness") {
        out = Field::roughness;
    } else {
        return false;
    }
    return true;
}

} // namespace

ElementNode with_initial_values(const ElementNode& node) {
    ElementNode copy = node;
    for (ElementProp& p : copy.props) {
        if (p.frame.empty()) {
            continue;
        }
        p.value = PropValue{};
        for (const FrameProgram& program : p.frame) {
            p.value.numbers.push_back(evaluate_program(program, StageClock{}));
        }
    }
    for (ElementNode& child : copy.children) {
        child = with_initial_values(child);
    }
    return copy;
}

std::string frame_prop_problem(const ElementSpec& spec, const PropSpec& ps, const ElementProp& p) {
    Field field{};
    if (!frame_field(spec.id, p.name, field)) {
        return "target:it cannot read the Stage clock";
    }
    if (p.frame.size() != component_count(ps.type)) {
        return "shape:it needs " + std::to_string(component_count(ps.type)) +
               " frame expression(s)";
    }
    for (const FrameProgram& program : p.frame) {
        const std::string why = validate_program(program);
        if (!why.empty()) {
            return "program:" + why;
        }
    }
    return {};
}

bool make_frame_binding(const ElementSpec& spec, const PropSpec& ps, const ElementProp& p, Handle h,
                        const std::string& path, FrameBinding& out) {
    Field field{};
    if (!frame_field(spec.id, p.name, field)) {
        return false;
    }
    out = FrameBinding{};
    out.handle = h;
    out.field = field;
    out.components = static_cast<std::uint8_t>(component_count(ps.type));
    for (std::size_t i = 0; i < p.frame.size() && i < out.programs.size(); ++i) {
        out.programs[i] = p.frame[i];
    }
    if (ps.type != PropType::boolean) {
        out.clamp = {ps.min, ps.max};
    }
    out.path = path + "." + p.name;
    return true;
}

} // namespace tessera::stage

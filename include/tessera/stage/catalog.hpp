// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/stage/tier.hpp"

#include <cstdint>
#include <span>
#include <string>
#include <string_view>

// The closed Stage element catalog (ADR-126 slice 1, docs/design/stage/scene-and-elements.md
// section 3.1): every 3D element, its typed props with defaults and ranges, the allowed children,
// the tier at which each prop becomes effective and a cost class. The catalog is data with an
// integer version; adding an element or a prop is additive. The front end, the builder and the
// generative UI sandbox all validate against this one table.

namespace tessera::stage {

// Bumped for every additive change to the table; hashed into the compile cache by its consumers.
inline constexpr int kCatalogVersion = 1;

enum class PropType : std::uint8_t {
    number,
    boolean,
    vec2,
    vec3,
    vec4,
    quaternion,
    color,
    enumeration,
    text,
    tier,
};

struct PropSpec {
    std::string_view name;
    PropType type = PropType::number;
    double min = 0.0; // for numbers and each vector component
    double max = 0.0;
    std::string_view
        default_value; // as authored, empty when the prop is required or has no default
    Tier effective_tier = Tier::poster; // the tier at which the prop starts to matter
    std::string_view enum_values;       // comma separated, for PropType::enumeration
    bool required = false;
};

enum class ElementRole : std::uint8_t { root, object, geometry, material, light, camera, gate };

struct ElementSpec {
    std::string_view id;
    ElementRole role = ElementRole::object;
    std::span<const PropSpec> props;
    // Comma separated element ids; "*object" stands for every element of role object, light and
    // camera.
    std::string_view children;
    // What the element adds to the scene budget: "none", "node", "triangles" (a geometry's triangle
    // count) or "light".
    std::string_view cost;
};

[[nodiscard]] std::span<const ElementSpec> catalog_elements() noexcept;
[[nodiscard]] const ElementSpec* find_element(std::string_view id) noexcept;
[[nodiscard]] const PropSpec* find_prop(const ElementSpec& element, std::string_view name) noexcept;
[[nodiscard]] bool child_allowed(const ElementSpec& parent, const ElementSpec& child) noexcept;

// The whole catalog as canonical JSON (stable key order, two-space indent): the shipped
// `ui/stage_elements.json` is exactly this text and a test keeps them equal.
[[nodiscard]] std::string catalog_json();

} // namespace tessera::stage

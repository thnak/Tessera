// SPDX-License-Identifier: MIT
//
// The two halves `icon_animate.cpp` builds on: a small reader of an icon body's XML, and the
// translation of one shape's SMIL animations into CSS.

#pragma once

#include <cstdint>
#include <expected>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::icons::detail {

struct Element {
    std::string name; // empty for the root that holds the body's top-level elements
    std::vector<std::pair<std::string, std::string>> attributes;
    std::vector<Element> children;

    [[nodiscard]] std::string attribute(std::string_view key) const;
    [[nodiscard]] bool has(std::string_view key) const;
};

// Empty when the body is not well formed or an attribute holds a quote, brace or angle bracket.
[[nodiscard]] std::optional<Element> parse_body(std::string_view body);

// The stylesheet text of one shape: `rule` (base values, `animation` and keyframes) and `still`
// (the reduced-motion rule with the end state). Both empty for a shape that needs no stylesheet.
struct ShapeCss {
    std::string rule;
    std::string still;
};

[[nodiscard]] std::expected<ShapeCss, std::string>
shape_css(const std::string& class_name, const std::vector<const Element*>& animations,
          const std::map<std::string, std::string>& base, std::string_view d, std::uint32_t width,
          std::uint32_t height, std::map<std::string, double>& ends);

} // namespace tessera::icons::detail

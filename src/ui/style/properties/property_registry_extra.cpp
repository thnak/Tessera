// SPDX-License-Identifier: MIT
//
// Registry entries that do not belong in the physical-longhand table of property_registry.cpp
// (stylesheet-v1 section 11, issue #250):
//
// * the `border` shorthand, which expands to the twelve physical border longhands;
// * the animation and transition names. Their grammars and expansion live in src/ui/animation/
//   (`animation_shorthand.cpp` for `animation`, `transition.cpp` for `transition`); the registry
//   only has to accept the names, so the cascade stores them and `@supports` answers true.
// * the name accessors the compatibility-matrix test walks.
//
// The animation and transition names all have an **empty initial value**: an animation or
// transition is absent until declared, which is what `parse_style_animations` and
// `parse_transition_list` already assume (they read the longhands only when `animation-name` /
// `transition-property` is present and otherwise fall back to the shorthand). Giving them a CSS
// initial value here would make every node look animated.

#include "tessera/ui/style/properties/property_registry.hpp"

#include <iterator>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::style {
namespace {

// `border` is `<width> || <style> || <color>` applied to all four sides, so it expands through the
// same BorderSide path as `border-inline-start`/`-end` (logical_properties.cpp) over twelve
// longhands instead of three.
constexpr const char* kBorderLonghands[] = {
    "border-top-width", "border-right-width", "border-bottom-width", "border-left-width",
    "border-top-style", "border-right-style", "border-bottom-style", "border-left-style",
    "border-top-color", "border-right-color", "border-bottom-color", "border-left-color",
};

} // namespace

void PropertyRegistry::register_extension_properties() {
    shorthands_["list-style"] = ShorthandInfo{
        {"list-style-type", "list-style-position", "list-style-image"}, ShorthandKind::Pair};
    // `font-variant` expands to its six longhands (property_font_variant.cpp, issue #998).
    shorthands_["font-variant"] = ShorthandInfo{
        {"font-variant-ligatures", "font-variant-numeric", "font-variant-caps",
         "font-variant-east-asian", "font-variant-position", "font-variant-alternates"},
        ShorthandKind::Pair};
    // `font` expands to the five longhands it names (property_font.cpp, issue #1883).
    shorthands_["font"] =
        ShorthandInfo{{"font-style", "font-weight", "font-size", "line-height", "font-family"},
                      ShorthandKind::Pair};
    // `container` expands to `container-name` and `container-type` (property_container.cpp).
    shorthands_["container"] =
        ShorthandInfo{{"container-name", "container-type"}, ShorthandKind::Pair};
    // `outline` expands to width, style and colour (property_outline.cpp).
    shorthands_["outline"] =
        ShorthandInfo{{"outline-width", "outline-style", "outline-color"}, ShorthandKind::Pair};
    shorthands_["text-decoration"] =
        ShorthandInfo{{"text-decoration-line", "text-decoration-style", "text-decoration-color",
                       "text-decoration-thickness"},
                      ShorthandKind::Pair};

    std::vector<std::string> border_longhands;
    border_longhands.reserve(std::size(kBorderLonghands));
    for (const char* name : kBorderLonghands) {
        border_longhands.emplace_back(name);
    }
    shorthands_["border"] = ShorthandInfo{std::move(border_longhands), ShorthandKind::BorderSide};
    // The four physical per-side shorthands (#1882) expand through the same BorderSide path as
    // `border-inline-start`: width, style and colour of one side.
    for (const char* side : {"top", "right", "bottom", "left"}) {
        const std::string base = std::string("border-") + side;
        shorthands_[base] = ShorthandInfo{{base + "-width", base + "-style", base + "-color"},
                                          ShorthandKind::BorderSide};
    }
}

std::vector<std::string_view> PropertyRegistry::shorthand_names() const {
    std::vector<std::string_view> names;
    names.reserve(shorthands_.size());
    for (const auto& [name, info] : shorthands_) {
        (void)info;
        names.push_back(name);
    }
    return names;
}

} // namespace tessera::ui::style

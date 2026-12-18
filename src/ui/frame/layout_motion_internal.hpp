// SPDX-License-Identifier: MIT
//
// What the two halves of layout motion (`layout_motion.cpp`, `layout_motion_size.cpp`) share.

#pragma once

#include "tessera/ui/style/cascade.hpp"
#include "tessera/ui/style/property_id.hpp"

#include <string_view>

namespace tessera::ui::frame::detail {

struct MotionModes {
    bool position = false;
    bool size = false;
};

// `layout-animation: none | position | size | all` of a computed style.
inline MotionModes motion_modes_of(const style::ComputedStyle& style) {
    const style::StyleValue value = style.keyword_or_raw(style::PropertyId::LayoutAnimation);
    MotionModes modes;
    if (!value) {
        return modes;
    }
    modes.position = *value == "position" || *value == "all";
    modes.size = *value == "size" || *value == "all";
    return modes;
}

// The layout properties element-transitions-v1.md section 3.7 lets an animation or transition
// drive, and only on an opted-in node: width, height, min-*, max-*, margin, padding, flex-basis,
// gap.
inline bool is_motion_layout_property(std::string_view property) {
    const auto starts = [&](std::string_view prefix) {
        return property.size() >= prefix.size() && property.substr(0, prefix.size()) == prefix;
    };
    return property == "width" || property == "height" || starts("min-") || starts("max-") ||
           property == "margin" || starts("margin-") || property == "padding" ||
           starts("padding-") || property == "flex-basis" || property == "gap" ||
           property == "row-gap" || property == "column-gap";
}

} // namespace tessera::ui::frame::detail

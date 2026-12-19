// SPDX-License-Identifier: MIT
//
// What the two halves of layout motion (`layout_motion.cpp`, `layout_motion_size.cpp`) share.

#pragma once

#include "tessera/foundation/value/property_id.hpp"
#include "tessera/foundation/value/style_value.hpp"
#include "tessera/ui/style/computed/computed_style.hpp"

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
    modes.position =
        style::keyword_equals(*value, "position") || style::keyword_equals(*value, "all");
    modes.size = style::keyword_equals(*value, "size") || style::keyword_equals(*value, "all");
    return modes;
}

// The layout properties element-transitions-v1.md section 3.7 lets an animation or transition
// drive, and only on an opted-in node: width, height, min-*, max-*, margin, padding, flex-basis,
// gap.
inline bool is_motion_layout_property(std::string_view property) {
    const auto starts = [&](std::string_view prefix) {
        return property.size() >= prefix.size() && property.substr(0, prefix.size()) == prefix;
    };
    return style::keyword_equals(property, "width") || style::keyword_equals(property, "height") ||
           starts("min-") || starts("max-") || style::keyword_equals(property, "margin") ||
           starts("margin-") || style::keyword_equals(property, "padding") || starts("padding-") ||
           style::keyword_equals(property, "flex-basis") ||
           style::keyword_equals(property, "gap") || style::keyword_equals(property, "row-gap") ||
           style::keyword_equals(property, "column-gap");
}

} // namespace tessera::ui::frame::detail

// SPDX-License-Identifier: MIT
//
// Computed style -> scroll runtime inputs (docs/specs/stylesheet-v1.md section 11): the properties
// that feed the scroll controller (`src/ui/scene/scroll.cpp`) and never trigger layout.
// `scrollbar-gutter` stays a layout input and is read directly by layout_style.cpp.

#include "scroll_snap_style.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style/color.hpp"
#include "tessera/ui/style/compiled_stylesheet.hpp"
#include "tessera/ui/style/scene_style.hpp"
#include "tessera/ui/style/scroll_style_sync.hpp"

#include <algorithm>
#include <cctype>
#include <sstream>
#include <string>
#include <string_view>

namespace tessera::ui::style {

using tessera::detail::trim;
namespace {

std::string keyword(const ComputedStyle& style, const char* property) {
    const auto value = style.find(property);
    if (value == nullptr) {
        return {};
    }
    std::string result(trim(*value));
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

ScrollBehavior scroll_behavior_value(const ComputedStyle& style) {
    return keyword(style, "scroll-behavior") == "smooth" ? ScrollBehavior::Smooth
                                                         : ScrollBehavior::Auto;
}

OverscrollBehavior overscroll_behavior_value(const ComputedStyle& style) {
    const std::string value = keyword(style, "overscroll-behavior");
    if (value == "contain") {
        return OverscrollBehavior::Contain;
    }
    if (value == "none") {
        return OverscrollBehavior::None;
    }
    return OverscrollBehavior::Auto;
}

OverscrollEffect overscroll_effect_value(const ComputedStyle& style) {
    const std::string value = keyword(style, "overscroll-effect");
    if (value == "none") {
        return OverscrollEffect::None;
    }
    if (value == "glow") {
        return OverscrollEffect::Glow;
    }
    if (value == "stretch") {
        return OverscrollEffect::Stretch;
    }
    if (value == "bounce") {
        return OverscrollEffect::Bounce;
    }
    // The initial request (registry initial `platform`): the HAL profile resolves it.
    return OverscrollEffect::Platform;
}

// `scrollbar-width` and `scrollbar-color` (thumb, then track) and the inline direction. An invalid
// or `auto` colour keeps the engine's neutral thumb; the property validator has already rejected a
// malformed value, so a failure here only means a form it does not model (a function with spaces).
ScrollbarLook scrollbar_look_value(const ComputedStyle& style) {
    ScrollbarLook look;
    const std::string width = keyword(style, "scrollbar-width");
    if (width == "thin") {
        look.width = ScrollbarWidth::Thin;
    } else if (width == "none") {
        look.width = ScrollbarWidth::None;
    }
    look.rtl = keyword(style, "direction") == "rtl";
    const std::string colors = keyword(style, "scrollbar-color");
    if (colors.empty() || colors == "auto") {
        return look;
    }
    std::istringstream words(colors);
    std::string thumb;
    std::string track;
    words >> thumb >> track;
    const ColorParseResult thumb_color = parse_color(thumb);
    const ColorParseResult track_color = parse_color(track);
    if (thumb_color.ok && track_color.ok) {
        look.has_thumb = true;
        look.thumb[0] = thumb_color.color.r;
        look.thumb[1] = thumb_color.color.g;
        look.thumb[2] = thumb_color.color.b;
        look.thumb[3] = thumb_color.color.a;
        // A fully transparent track is the CSS way to say "no track".
        look.has_track = track_color.color.a > 0.0f;
        look.track[0] = track_color.color.r;
        look.track[1] = track_color.color.g;
        look.track[2] = track_color.color.b;
        look.track[3] = track_color.color.a;
    }
    return look;
}

} // namespace

bool apply_scroll_style(Node& node, const ComputedStyle& style) {
    apply_scroll_snap_style(node, style);
    bool changed = false;
    const ScrollBehavior behavior = scroll_behavior_value(style);
    if (behavior != node.scroll_behavior()) {
        node.set_scroll_behavior(behavior);
        changed = true;
    }
    const OverscrollBehavior overscroll = overscroll_behavior_value(style);
    if (overscroll != node.overscroll_behavior()) {
        node.set_overscroll_behavior(overscroll);
        changed = true;
    }
    const OverscrollEffect effect = overscroll_effect_value(style);
    if (effect != node.overscroll_effect()) {
        node.set_overscroll_effect(effect);
        changed = true;
    }
    const ScrollbarLook look = scrollbar_look_value(style);
    if (!(look == node.scrollbar_look())) {
        node.set_scrollbar_look(look);
        changed = true;
    }
    return changed;
}

namespace {

void sync_node(Node& node, SceneStyleTree& tree, const CompiledStyleSheet& sheet,
               ScrollStyleSyncResult& result) {
    const ComputedStyle computed = tree.compute(sheet, node);
    ++result.nodes;
    if (apply_scroll_style(node, computed)) {
        ++result.changed;
    }
    for (const auto& child : node.live_children()) {
        sync_node(*child, tree, sheet, result);
    }
}

} // namespace

ScrollStyleSyncResult sync_scroll_style(Node& root, SceneStyleTree& tree,
                                        const CompiledStyleSheet& sheet) {
    ScrollStyleSyncResult result;
    sync_node(root, tree, sheet, result);
    return result;
}

} // namespace tessera::ui::style

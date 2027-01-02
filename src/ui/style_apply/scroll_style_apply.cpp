// SPDX-License-Identifier: MIT
//
// Computed style -> the scene node's scroll runtime inputs (docs/specs/stylesheet-v1.md section
// 11). Paint-side because it writes the scene graph; the cascade that produced the style is not
// linked.

#include "scroll_snap_apply.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/aggregate_values.hpp"
#include "tessera/foundation/value/typed_value.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/style_apply/scroll_style_apply.hpp"

#include <algorithm>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>
#include <variant>

namespace tessera::ui::style_apply {

using style::AggregateValue;
using style::ComputedStyle;
using style::PropertyId;
using style::ScrollbarColorValue;
using style::ValueTag;

using tessera::detail::trim;
namespace {

std::string keyword(const ComputedStyle& style, PropertyId id) {
    // Typed delta first: keyword properties project without building the derived text view.
    if (const auto typed = style.find_typed(id)) {
        if (typed->tag == ValueTag::Keyword || typed->tag == ValueTag::InlineKeyword) {
            return std::string(style.typed_keyword(id));
        }
        return {};
    }
    const auto value = style.find(id);
    if (value == nullptr) {
        return {};
    }
    std::string result(trim(*value));
    std::transform(result.begin(), result.end(), result.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return result;
}

ScrollBehavior scroll_behavior_value(const ComputedStyle& style) {
    return keyword(style, PropertyId::ScrollBehavior) == "smooth" ? ScrollBehavior::Smooth
                                                                  : ScrollBehavior::Auto;
}

OverscrollBehavior overscroll_behavior_value(const ComputedStyle& style) {
    const std::string value = keyword(style, PropertyId::OverscrollBehavior);
    if (value == "contain") {
        return OverscrollBehavior::Contain;
    }
    if (value == "none") {
        return OverscrollBehavior::None;
    }
    return OverscrollBehavior::Auto;
}

OverflowAnchor overflow_anchor_value(const ComputedStyle& style) {
    return keyword(style, PropertyId::OverflowAnchor) == "none" ? OverflowAnchor::None
                                                                : OverflowAnchor::Auto;
}

OverscrollEffect overscroll_effect_value(const ComputedStyle& style) {
    const std::string value = keyword(style, PropertyId::OverscrollEffect);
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
// As in a browser, `visible` (the default) computes to `auto` when the other axis is `hidden`,
// `auto` or `scroll`, so that axis scrolls too.
bool overflow_scrolls(const ComputedStyle& style, PropertyId id, PropertyId other) {
    const std::string value = keyword(style, id);
    if (value == "auto" || value == "scroll") {
        return true;
    }
    if (!value.empty() && value != "visible") {
        return false;
    }
    const std::string across = keyword(style, other);
    return across == "auto" || across == "scroll" || across == "hidden";
}

ScrollbarLook scrollbar_look_value(const ComputedStyle& style) {
    ScrollbarLook look;
    const std::string width = keyword(style, PropertyId::ScrollbarWidth);
    if (width == "thin") {
        look.width = ScrollbarWidth::Thin;
    } else if (width == "none") {
        look.width = ScrollbarWidth::None;
    }
    look.rtl = keyword(style, PropertyId::Direction) == "rtl";
    if (keyword(style, PropertyId::ScrollbarColor) == "auto") {
        return look;
    }
    if (const AggregateValue* aggregate = style.aggregate(PropertyId::ScrollbarColor)) {
        if (const auto* colors = std::get_if<ScrollbarColorValue>(aggregate)) {
            look.has_thumb = true;
            look.thumb[0] = colors->thumb.r;
            look.thumb[1] = colors->thumb.g;
            look.thumb[2] = colors->thumb.b;
            look.thumb[3] = colors->thumb.a;
            // A fully transparent track is the CSS way to say "no track".
            look.has_track = colors->track.a > 0.0f;
            look.track[0] = colors->track.r;
            look.track[1] = colors->track.g;
            look.track[2] = colors->track.b;
            look.track[3] = colors->track.a;
        }
    }
    return look;
}

} // namespace

namespace {

// Everything `apply_scroll_style` reads from a style, resolved once per shared style and kept with
// it: the paint sync applies it to every node it visits, and the property reads cost far more than
// the comparisons that follow.
struct ScrollInputs {
    SnapInputs snap;
    ScrollBehavior behavior;
    OverscrollBehavior overscroll;
    OverscrollEffect effect;
    OverflowAnchor anchor;
    ScrollbarLook look;
    std::optional<sticky::Insets> sticky;
    bool scroll_x;
    bool scroll_y;
};

ScrollInputs resolve_scroll_inputs(const ComputedStyle& style) {
    return ScrollInputs{resolve_snap_inputs(style),
                        scroll_behavior_value(style),
                        overscroll_behavior_value(style),
                        overscroll_effect_value(style),
                        overflow_anchor_value(style),
                        scrollbar_look_value(style),
                        resolve_sticky_insets(style),
                        overflow_scrolls(style, PropertyId::OverflowX, PropertyId::OverflowY),
                        overflow_scrolls(style, PropertyId::OverflowY, PropertyId::OverflowX)};
}

} // namespace

bool apply_scroll_style(Node& node, const ComputedStyle& style) {
    const ScrollInputs& inputs =
        style.derived<ScrollInputs>(ComputedStyle::DerivedSlot::Scroll, resolve_scroll_inputs);
    bool changed = apply_scroll_snap_inputs(node, inputs.snap);
    if (inputs.behavior != node.scroll_behavior()) {
        node.set_scroll_behavior(inputs.behavior);
        changed = true;
    }
    if (inputs.overscroll != node.overscroll_behavior()) {
        node.set_overscroll_behavior(inputs.overscroll);
        changed = true;
    }
    if (inputs.effect != node.overscroll_effect()) {
        node.set_overscroll_effect(inputs.effect);
        changed = true;
    }
    if (inputs.anchor != node.overflow_anchor()) {
        node.set_overflow_anchor(inputs.anchor);
        changed = true;
    }
    if (!(inputs.look == node.scrollbar_look())) {
        node.set_scrollbar_look(inputs.look);
        changed = true;
    }
    changed = sticky::set(node, inputs.sticky) || changed;
    // `Scroll` takes its axes from its prop, and a text field scrolls its own text.
    const ElementKind kind = node.element_kind();
    if (kind != ElementKind::Scroll && kind != ElementKind::TextInput &&
        kind != ElementKind::TextArea) {
        const bool before = node.css_scrollable();
        node.set_css_scroll(inputs.scroll_x, inputs.scroll_y);
        changed = changed || before != node.css_scrollable();
    }
    return changed;
}

} // namespace tessera::ui::style_apply

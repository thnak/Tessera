// SPDX-License-Identifier: MIT

#include "grid_areas.hpp"
#include "layout/scroll_snap_values.hpp"
#include "property_font_variant.hpp"
#include "property_list_style.hpp"
#include "property_text_decoration.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/backdrop_filter.hpp"
#include "tessera/foundation/value/blend_mode.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/filter_value.hpp"
#include "tessera/foundation/value/layer_geometry.hpp"
#include "tessera/foundation/value/svg_paint_values.hpp"
#include "tessera/foundation/value/transform_types.hpp"
#include "tessera/ui/animation/animation_range.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/computed/cursor_value.hpp"
#include "tessera/ui/style/computed/text_decoration.hpp"
#include "tessera/ui/style/layout/grid_values.hpp"
#include "tessera/ui/style/properties/interaction_values.hpp"
#include "tessera/ui/style/properties/supports.hpp"
#include "tessera/ui/style/selector/selector.hpp"
#include "tessera/ui/style/text/counters.hpp"
#include "tessera/ui/style/text/list_style.hpp"
#include "tessera/ui/style/transform/transform.hpp"
#include "tessera/ui/style/values/backdrop_filter_parse.hpp"
#include "tessera/ui/style/values/filter_parse.hpp"
#include "tessera/ui/style/values/layer_geometry_parse.hpp"
#include "tessera/ui/style/values/svg_paint_parse.hpp"
#include "text/font_misc_values.hpp"
#include "text/text_flow_values.hpp"
#include "ui_misc_values.hpp"
#include "var/substitution.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace tessera::ui::style {

using tessera::detail::lower;
namespace {

std::string trim(std::string_view value) {
    return std::string(tessera::detail::trim(value));
}

bool keyword_in(std::string_view value, const std::vector<std::string_view>& allowed) {
    const std::string normalized = lower(trim(value));
    return std::find(allowed.begin(), allowed.end(), normalized) != allowed.end();
}

bool value_supported(std::string_view property, std::string_view value) {
    const std::string normalized = lower(trim(value));
    if (normalized.empty()) {
        return false;
    }
    if (normalized == "inherit" || normalized == "initial" || normalized == "unset" ||
        normalized == "revert" || normalized == "revert-layer" ||
        detail::has_substitution_function(normalized)) {
        return true;
    }

    if (property == "display") {
        return keyword_in(normalized, {"block",
                                       "inline",
                                       "inline-block",
                                       "flex",
                                       "inline-flex",
                                       "grid",
                                       "inline-grid",
                                       "grid-lanes",
                                       "none",
                                       "contents",
                                       "table",
                                       "inline-table",
                                       "table-row",
                                       "table-cell",
                                       "table-row-group",
                                       "table-header-group",
                                       "table-footer-group",
                                       "table-column",
                                       "table-column-group",
                                       "table-caption",
                                       "list-item"});
    }
    if (property == "position") {
        return keyword_in(normalized, {"static", "relative", "absolute", "fixed", "sticky"});
    }
    if (property == "flex-direction") {
        return keyword_in(normalized, {"row", "row-reverse", "column", "column-reverse"});
    }
    if (property == "flex-wrap") {
        return keyword_in(normalized, {"nowrap", "wrap", "wrap-reverse"});
    }
    if (property == "overflow" || property == "overflow-x" || property == "overflow-y") {
        return keyword_in(normalized, {"visible", "hidden", "scroll", "auto", "clip"});
    }
    // Scroll runtime/style inputs (stylesheet-v1 section 11); as strict as the validator.
    if (property == "scroll-behavior") {
        return keyword_in(normalized, {"auto", "smooth"});
    }
    if (property == "overscroll-behavior") {
        return keyword_in(normalized, {"auto", "contain", "none"});
    }
    if (property == "overflow-anchor") {
        return keyword_in(normalized, {"auto", "none"});
    }
    if (property == "overscroll-effect") {
        return keyword_in(normalized, {"none", "glow", "stretch", "bounce", "platform"});
    }
    if (property == "scrollbar-gutter") {
        return keyword_in(normalized, {"auto", "stable"});
    }
    if (property == "translate" || property == "rotate" || property == "scale") {
        return valid_individual_transform(property, normalized);
    }
    if (is_font_misc_property(property)) {
        return font_misc_value_valid(property, normalized);
    }
    if (is_scroll_snap_property(property)) {
        return scroll_snap_value_valid(property, normalized);
    }
    if (is_ui_misc_property(property)) {
        return ui_misc_value_valid(property, normalized);
    }
    // SVG paint for `Path` (issue #1883 slice 6): as strict as the declaration validator.
    if (is_svg_paint_property(property)) {
        return svg_paint_value_valid(property, normalized);
    }
    if (property == "box-sizing") {
        return keyword_in(normalized, {"content-box", "border-box"});
    }
    // Glass (glass-v1 section 2): `@supports (backdrop-filter: blur(1px))` is true wherever glass
    // is implemented, and is as strict as the declaration validator.
    if (property == "backdrop-filter" || property == "-webkit-backdrop-filter") {
        return parse_backdrop_filter(normalized).ok();
    }
    if (property == "filter") {
        return parse_filter(normalized).ok();
    }
    // `mix-blend-mode` (Compositing 1 section 5): as strict as the declaration validator, which
    // shares the blend_mode.hpp grammar.
    if (property == "mix-blend-mode") {
        return is_supported_blend_mode(normalized);
    }
    if (property == "background-clip" || property == "-webkit-background-clip") {
        return keyword_in(normalized, {"border-box", "text"});
    }
    // Background layer geometry (issue #1883 slice 5): as strict as the declaration validator.
    if (property == "background-size") {
        return parse_layer_size_list(normalized).has_value();
    }
    if (property == "background-position") {
        return parse_layer_position_list(normalized).has_value();
    }
    if (property == "background-repeat") {
        return parse_layer_repeat_list(normalized).has_value();
    }
    if (property == "font-style") {
        return keyword_in(normalized, {"normal", "italic", "oblique"});
    }
    // The text keyword grammars (white-space, text-transform, text-overflow and the line-breaking
    // family) live in text_flow_values.cpp, shared with the declaration validator.
    if (is_text_flow_property(property)) {
        return text_flow_value_valid(property, normalized);
    }
    if (property == "text-align") {
        return keyword_in(normalized, {"start", "end", "left", "right", "center", "justify"});
    }
    if (property == "text-align-last") {
        return keyword_in(normalized,
                          {"auto", "start", "end", "left", "right", "center", "justify"});
    }
    if (property == "text-decoration") {
        return !expand_text_decoration_shorthand(
                    Declaration{"text-decoration", normalized, false, 0})
                    .declarations.empty();
    }
    if (property == "font-variant") {
        return !expand_font_variant_shorthand(Declaration{"font-variant", normalized, false, 0})
                    .declarations.empty();
    }
    if (property == "list-style") {
        return !expand_list_style_shorthand(Declaration{"list-style", normalized, false, 0})
                    .declarations.empty();
    }
    if (property == "list-style-type") {
        return parse_list_style_type(normalized).has_value();
    }
    if (property == "list-style-image") {
        return parse_list_style_image(normalized).has_value();
    }
    if (property == "list-style-position") {
        return is_supported_list_style_position(normalized);
    }
    // CSS counters and generated content (issue #1005), the same grammar as the resolver.
    if (property == "counter-reset" || property == "counter-increment" ||
        property == "counter-set") {
        return parse_counter_values(normalized).has_value();
    }
    if (property == "content") {
        return is_supported_content(normalized);
    }
    if (property == "text-decoration-line") {
        return parse_text_decoration_line(normalized).has_value();
    }
    if (property == "text-decoration-style") {
        return is_supported_text_decoration_style(normalized);
    }
    if (property == "text-decoration-color") {
        // A `from currentColor` relative colour (or a nested `color-mix`/`light-dark`) only the
        // computed-value pass can resolve answers true here, as the validator does.
        return normalized == "currentcolor" ||
               normalized.find("(from currentcolor") != std::string::npos ||
               normalized.find("color-mix(") != std::string::npos ||
               normalized.find("light-dark(") != std::string::npos || parse_color(normalized).ok;
    }
    if (property == "text-decoration-thickness") {
        return is_supported_text_decoration_thickness(normalized);
    }
    if (property == "text-underline-offset") {
        return is_supported_text_underline_offset(normalized);
    }
    if (property == "vertical-align") {
        return is_supported_vertical_align(normalized);
    }
    if (property == "visibility") {
        return keyword_in(normalized, {"visible", "hidden", "collapse"});
    }
    if (property == "direction") {
        return keyword_in(normalized, {"ltr", "rtl"});
    }
    // CSS Grid (docs/specs/grid-v1.md): exactly as strict as the declaration validator.
    if (is_grid_value_property(property)) {
        return is_supported_grid_value(property, normalized);
    }
    if (property == "grid-template") {
        return !expand_grid_template_shorthand(Declaration{"grid-template", normalized, false, 0})
                    .declarations.empty();
    }
    if (property == "grid-area") {
        return !expand_grid_area_shorthand(Declaration{"grid-area", normalized, false, 0})
                    .declarations.empty();
    }
    if (property == "writing-mode") {
        return keyword_in(normalized, {"horizontal-tb", "vertical-rl", "vertical-lr"});
    }
    // Interaction properties (issue #247, stylesheet-v1 section 11): as strict as the validator.
    if (is_interaction_value_property(property)) {
        return is_supported_interaction_value(property, normalized);
    }
    // `cursor` (issue #191): the same keyword table the validator and the scene sync use, so
    // `@supports (cursor: pointer)` is true and `@supports (cursor: url(x))` is false.
    if (property == "cursor") {
        return is_supported_cursor_value(normalized);
    }
    // `animation-range`: the longhand parser itself (header-only).
    if (property == "animation-range") {
        std::string_view rest = normalized;
        tessera::ui::animation::AnimationRange range;
        while (true) {
            const std::size_t comma = rest.find(',');
            if (!tessera::ui::animation::parse_animation_range(rest.substr(0, comma), range)) {
                return false;
            }
            if (comma == std::string_view::npos) {
                return true;
            }
            rest.remove_prefix(comma + 1);
        }
    }
    // `animation-timeline` (issue #1721 subset): exactly the forms the longhand parser accepts —
    // `none`, `scroll()`/`scroll(x)`/`scroll(y)`, `view()`/`view(x)`/`view(y)` and the logical
    // `view(block)`/`view(inline)`; named timelines stay false.
    if (property == "animation-timeline") {
        const auto one = [](std::string_view item) {
            item = tessera::detail::trim(item);
            return item == "none" || item == "scroll()" || item == "scroll(x)" ||
                   item == "scroll(y)" || item == "view()" || item == "view(x)" ||
                   item == "view(y)" || item == "view(block)" || item == "view(inline)";
        };
        std::size_t at = 0;
        while (at <= normalized.size()) {
            const std::size_t comma = normalized.find(',', at);
            if (!one(normalized.substr(at, comma == std::string_view::npos ? std::string_view::npos
                                                                           : comma - at))) {
                return false;
            }
            if (comma == std::string_view::npos) {
                break;
            }
            at = comma + 1;
        }
        return true;
    }
    return true;
}

} // namespace

bool evaluate_supports(const SupportsCondition& condition, const PropertyRegistry& registry) {
    switch (condition.kind) {
    case SupportsKind::Declaration: {
        const std::string property = lower(trim(condition.property));
        return registry.supported(property) && value_supported(property, condition.value);
    }
    case SupportsKind::Selector:
        return selector_supported(condition.selector);
    case SupportsKind::Not:
        return condition.children.empty()
                   ? false
                   : !evaluate_supports(condition.children.front(), registry);
    case SupportsKind::And:
        for (const SupportsCondition& child : condition.children) {
            if (!evaluate_supports(child, registry)) {
                return false;
            }
        }
        return !condition.children.empty();
    case SupportsKind::Or:
        for (const SupportsCondition& child : condition.children) {
            if (evaluate_supports(child, registry)) {
                return true;
            }
        }
        return false;
    }
    return false;
}

} // namespace tessera::ui::style

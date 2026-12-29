// SPDX-License-Identifier: MIT

#include "layout/scroll_snap_values.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/background_layers.hpp"
#include "tessera/foundation/value/blend_mode.hpp"
#include "tessera/foundation/value/color_value.hpp"
#include "tessera/foundation/value/layer_geometry.hpp"
#include "tessera/foundation/value/mask_layers.hpp"
#include "tessera/foundation/value/svg_paint_values.hpp"
#include "tessera/foundation/value/transform_types.hpp"
#include "tessera/ui/style/color/color.hpp"
#include "tessera/ui/style/computed/cursor_value.hpp"
#include "tessera/ui/style/computed/text_decoration.hpp"
#include "tessera/ui/style/layout/grid_values.hpp"
#include "tessera/ui/style/properties/property_value_validation.hpp"
#include "tessera/ui/style/text/counters.hpp"
#include "tessera/ui/style/text/font_variant.hpp"
#include "tessera/ui/style/text/font_variant_alternates.hpp"
#include "tessera/ui/style/text/list_style.hpp"
#include "tessera/ui/style/transform/transform.hpp"
#include "tessera/ui/style/values/background_layers_parse.hpp"
#include "tessera/ui/style/values/layer_geometry_parse.hpp"
#include "tessera/ui/style/values/mask_parse.hpp"
#include "tessera/ui/style/values/svg_paint_parse.hpp"
#include "text/font_misc_values.hpp"
#include "text/text_flow_values.hpp"
#include "ui_misc_values.hpp"
#include "values/calc_fold.hpp"
#include "var/substitution.hpp"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <string>
#include <string_view>
#include <vector>

namespace tessera::ui::style {

using tessera::detail::lower;
using tessera::detail::trim;
namespace {

// True when `word` appears in `text` as a whole keyword (not inside `inset-x` or a longer name).
bool has_keyword(std::string_view text, std::string_view word) {
    std::size_t at = text.find(word);
    while (at != std::string_view::npos) {
        const bool left_ok = at == 0 || !(std::isalnum(static_cast<unsigned char>(text[at - 1])) ||
                                          text[at - 1] == '-');
        const std::size_t end = at + word.size();
        const bool right_ok =
            end >= text.size() ||
            !(std::isalnum(static_cast<unsigned char>(text[end])) || text[end] == '-');
        if (left_ok && right_ok) {
            return true;
        }
        at = text.find(word, at + 1);
    }
    return false;
}

// The scroll runtime properties are single-keyword grammars in V1 (docs/specs/stylesheet-v1.md
// section 11); the two-value forms CSS allows are not implemented and are reported as unsupported.
bool is_single_keyword(std::string_view value, std::initializer_list<std::string_view> allowed) {
    const std::string_view token = trim(value);
    if (token.empty() || token.find_first_of(" \t\r\n\f") != std::string_view::npos) {
        return false;
    }
    return std::find(allowed.begin(), allowed.end(), token) != allowed.end();
}

bool is_scroll_style_property(std::string_view property) {
    return property == "scroll-behavior" || property == "overscroll-behavior" ||
           property == "overscroll-effect" || property == "scrollbar-gutter" ||
           property == "overflow-anchor";
}

bool scroll_style_value_supported(std::string_view property, std::string_view value) {
    if (property == "scroll-behavior") {
        return is_single_keyword(value, {"auto", "smooth"});
    }
    // CSS Scroll Anchoring 1: exactly the two keywords, like the other scroll inputs.
    if (property == "overflow-anchor") {
        return is_single_keyword(value, {"auto", "none"});
    }
    if (property == "overscroll-behavior") {
        return is_single_keyword(value, {"auto", "contain", "none"});
    }
    // The exact names of docs/specs/animation-v1.md section 7 (OverscrollEffect).
    if (property == "overscroll-effect") {
        return is_single_keyword(value, {"none", "glow", "stretch", "bounce", "platform"});
    }
    if (property == "scrollbar-gutter") {
        return is_single_keyword(value, {"auto", "stable"});
    }
    return true;
}

const char* scroll_style_message(std::string_view property) {
    if (property == "scroll-behavior") {
        return "scroll-behavior takes one of auto or smooth";
    }
    if (property == "overscroll-behavior") {
        return "overscroll-behavior takes one of auto, contain or none";
    }
    if (property == "overflow-anchor") {
        return "overflow-anchor takes one of auto or none";
    }
    if (property == "overscroll-effect") {
        return "overscroll-effect takes one of none, glow, stretch, bounce or platform";
    }
    return "scrollbar-gutter takes one of auto or stable";
}

// The text-decoration longhands and `vertical-align` (docs/design/text-decoration.md): empty when
// `value` is drawable, otherwise the message naming the accepted grammar.
const char* text_decoration_value_error(std::string_view property, std::string_view value) {
    if (property == "text-decoration-line") {
        return parse_text_decoration_line(value)
                   ? nullptr
                   : "text-decoration-line takes none or a set of underline, overline and "
                     "line-through without repeats; blink and the error lines are not supported";
    }
    if (property == "text-decoration-style") {
        return is_supported_text_decoration_style(value)
                   ? nullptr
                   : "only solid text-decoration-style is supported";
    }
    if (property == "text-decoration-color") {
        const std::string text = lower(trim(value));
        // A relative colour whose origin is `currentColor` (or a `from <color>` only the
        // computed-value pass can resolve) would fail `parse_color` here without a context;
        // accept the `from currentcolor` shape so the declaration reaches that pass.
        const bool relative_current = text.find("(from currentcolor") != std::string::npos ||
                                      text.find("color-mix(") != std::string::npos ||
                                      text.find("light-dark(") != std::string::npos;
        return text == "currentcolor" || relative_current || parse_color(text).ok
                   ? nullptr
                   : "text-decoration-color takes currentColor or a colour";
    }
    if (property == "text-decoration-thickness") {
        return is_supported_text_decoration_thickness(value)
                   ? nullptr
                   : "text-decoration-thickness takes auto, from-font or a px/em/rem length";
    }
    if (property == "text-underline-offset") {
        return is_supported_text_underline_offset(value)
                   ? nullptr
                   : "text-underline-offset takes auto or a px/em/rem length (negative allowed); a "
                     "percentage is not supported";
    }
    if (property == "vertical-align") {
        // The CSS-wide keywords stay: the user-agent sheet's cells take their row's value with
        // `inherit` (docs/design/table-layout.md section 3).
        if (value == "inherit" || value == "initial" || value == "unset" || value == "revert" ||
            value == "revert-layer") {
            return nullptr;
        }
        return is_supported_vertical_align(value)
                   ? nullptr
                   : "vertical-align takes baseline, sub, super, top, middle, bottom or a "
                     "px/em/rem "
                     "length; text-top, text-bottom and percentages are not supported";
    }
    return nullptr;
}

// The diagnostic for a `cursor` form V1 does not implement (the grammar is
// `computed/cursor_value.hpp`). Appends exactly one `UnsupportedValue` for a `url(...)` list or an
// unknown keyword; a supported keyword, a CSS-wide keyword and a `var()` reference are not judged
// here.
void report_unsupported_cursor_value(std::string_view value, std::size_t offset,
                                     std::vector<StyleDiagnostic>& out) {
    const std::string_view normalized = trim(value);
    // CSS-wide keywords are the cascade's business, and a `var()` reference is judged after
    // substitution: neither is a value-form diagnostic here.
    if (normalized.empty() || tessera::detail::equals_lower(normalized, "inherit") ||
        tessera::detail::equals_lower(normalized, "initial") ||
        tessera::detail::equals_lower(normalized, "unset") ||
        tessera::detail::equals_lower(normalized, "revert") ||
        tessera::detail::equals_lower(normalized, "revert-layer") ||
        normalized.find("var(") != std::string_view::npos ||
        is_supported_cursor_value(normalized)) {
        return;
    }
    std::string message = "cursor does not support the value `";
    message += normalized;
    message += "` (V1 implements the CSS cursor keywords; `url()` cursor lists are not supported)";
    out.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, offset, "cursor",
                                  std::move(message)});
}

} // namespace

bool validate_property_value(const Declaration& declaration, std::string_view property,
                             std::vector<StyleDiagnostic>& out) {
    const std::string value = lower(declaration.value);
    // ADR-143 sections 7 and 9 item 7: "masonry" was the feature's earlier name. It is not a
    // `display` value; the grid lanes formatting context is spelled `display: grid-lanes`. Drop the
    // declaration with the unsupported-value diagnostic instead of letting it fall through to the
    // default context.
    if (property == "display" && value == "masonry") {
        out.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset,
                                      std::string(property),
                                      "display: masonry is not supported; the lane layout is "
                                      "spelled display: grid-lanes"});
        return false;
    }
    if (property == "list-style-type" || property == "list-style-position") {
        // A `var()` reference is substituted after this check; judge the resolved text then.
        if (detail::has_substitution_function(value)) {
            return true;
        }
        const bool ok = property == "list-style-type" ? parse_list_style_type(value).has_value()
                                                      : is_supported_list_style_position(value);
        if (!ok) {
            out.push_back(StyleDiagnostic{
                StyleDiagnosticKind::UnsupportedValue, declaration.offset, std::string(property),
                property == "list-style-type"
                    ? "list-style-type takes none, disc, circle, square, decimal, lower-alpha, "
                      "upper-alpha, lower-roman or upper-roman; other counter styles are not drawn"
                    : "list-style-position takes outside or inside"});
        }
        return ok;
    }
    if (property == "list-style-image") {
        if (detail::has_substitution_function(value) ||
            parse_list_style_image(declaration.value).has_value()) {
            return true;
        }
        out.push_back(StyleDiagnostic{
            StyleDiagnosticKind::UnsupportedValue, declaration.offset, std::string(property),
            "list-style-image takes none or one url() naming an asset; image-set() and gradients "
            "are not drawn"});
        return false;
    }
    // CSS counters and generated `content` (issue #1005, docs/design/counters.md). The grammar is
    // shared with the resolver, so a value accepted here is one the resolver can substitute.
    if (property == "counter-reset" || property == "counter-increment" ||
        property == "counter-set") {
        if (detail::has_substitution_function(value) || parse_counter_values(declaration.value)) {
            return true;
        }
        out.push_back(StyleDiagnostic{
            StyleDiagnosticKind::UnsupportedValue, declaration.offset, std::string(property),
            "counter-reset, counter-increment or counter-set takes none or a list of counter "
            "names with an optional integer"});
        return false;
    }
    if (property == "content") {
        if (detail::has_substitution_function(value) || is_supported_content(declaration.value)) {
            return true;
        }
        out.push_back(StyleDiagnostic{
            StyleDiagnosticKind::UnsupportedValue, declaration.offset, std::string(property),
            "content takes normal, none, strings and counter()/counters(); attr(), url() and the "
            "quote keywords are not generated yet"});
        return false;
    }
    if (property == kFontVariantAlternatesProperty) {
        if (detail::has_substitution_function(value) || parse_font_variant_alternates(value)) {
            return true;
        }
        out.push_back(StyleDiagnostic{
            StyleDiagnosticKind::UnsupportedValue, declaration.offset, std::string(property),
            "font-variant-alternates takes normal or stylistic(), swash(), ornaments(), "
            "annotation(), styleset(), character-variant() and historical-forms, each at most "
            "once (docs/design/text.md section 3.1); the declaration is ignored"});
        return false;
    }
    // SVG paint and `d` for `Path` (issue #1883 slice 6, #1322): the shared grammar in
    // svg_paint_values.cpp.
    // A `var()` reference is substituted after this check; judge the resolved text then.
    if (is_svg_paint_property(property)) {
        if (detail::has_substitution_function(value) ||
            svg_paint_value_valid(property, declaration.value)) {
            return true;
        }
        out.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset,
                                      std::string(property), svg_paint_value_message(property)});
        return false;
    }
    if (property.starts_with("font-variant-")) {
        // The five keyword groups (font_variant.hpp). An unknown or conflicting value drops the
        // declaration whole, as CSS does for an invalid value. A `var()` is judged once resolved.
        constexpr FontVariantGroup kGroups[] = {
            FontVariantGroup::Ligatures, FontVariantGroup::Numeric, FontVariantGroup::Caps,
            FontVariantGroup::EastAsian, FontVariantGroup::Position};
        for (const FontVariantGroup group : kGroups) {
            if (font_variant_property(group) != property) {
                continue;
            }
            if (detail::has_substitution_function(value) ||
                parse_font_variant_value(group, value)) {
                return true;
            }
            out.push_back(StyleDiagnostic{
                StyleDiagnosticKind::UnsupportedValue, declaration.offset, std::string(property),
                std::string(property) +
                    " takes normal or its keywords without conflicts (docs/design/text.md "
                    "section 3.1); the declaration is ignored"});
            return false;
        }
        return true;
    }
    if (property.starts_with("text-decoration-") || property == "vertical-align" ||
        property == "text-underline-offset") {
        // A `var()` reference is substituted after this check; judge the resolved text then.
        if (detail::has_substitution_function(value)) {
            return true;
        }
        if (const char* message = text_decoration_value_error(property, value)) {
            out.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset,
                                          std::string(property), message});
            return false;
        }
        return true;
    }
    // `cursor` (issue #191) is a closed keyword set plus the `url()` list V1 does not implement.
    // The declaration is kept on an unsupported form: the computed value falls back to the initial
    // `auto`, so the scene still has a cursor to read while the diagnostic names the form. Its
    // grammar lives in cursor_value.cpp, shared with `@supports` and the scene sync.
    if (property == "cursor") {
        report_unsupported_cursor_value(value, declaration.offset, out);
        return true;
    }
    // `mix-blend-mode` (Compositing 1 section 5): one keyword of blend_mode.hpp, shared with
    // `@supports` and the paint pass. A `var()` reference is substituted after this check, so it
    // is judged on the resolved text instead; anything else outside the grammar drops the
    // declaration, keeping the initial `normal`.
    if (property == "mix-blend-mode") {
        if (detail::has_substitution_function(value) || is_supported_blend_mode(value)) {
            return true;
        }
        out.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset,
                                      std::string(property),
                                      "mix-blend-mode takes one of normal, multiply, screen, "
                                      "overlay, darken, lighten, color-dodge, color-burn, "
                                      "hard-light, soft-light, difference, exclusion, plus, hue, "
                                      "saturation, color or luminosity"});
        return false;
    }
    // The layer-list grammar is the one in background_layers.hpp (issue #614): a comma-separated
    // list of `linear-gradient()` and `none`, painted bottom to top. A value outside it keeps the
    // declaration (the paint pass then draws no image) and says why, once. A `var()` reference is
    // substituted after this check, so it is judged on the resolved text instead.
    if (property == "background-image" || property == "mask-image") {
        const std::string_view text = trim(value);
        if (!detail::has_substitution_function(text) && !parse_background_layers(text)) {
            out.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset,
                                          std::string(property),
                                          "only a comma-separated list of linear-gradient() or "
                                          "radial-gradient() (optionally repeating-, 2 to 8 colour "
                                          "stops) and none is supported; no image is painted"});
        }
        return true;
    }
    // The background geometry lists (layer_geometry.hpp, issue #1883 slice 5). The same inclusive
    // list grammar as the mask side; an invalid list drops the declaration with one diagnostic.
    if (property == "background-size" || property == "background-position" ||
        property == "background-repeat") {
        const std::string_view text = trim(value);
        if (detail::has_substitution_function(text)) {
            return true;
        }
        const bool ok = property == "background-size" ? parse_layer_size_list(text).has_value()
                        : property == "background-position"
                            ? parse_layer_position_list(text).has_value()
                            : parse_layer_repeat_list(text).has_value();
        if (!ok) {
            out.push_back(StyleDiagnostic{
                StyleDiagnosticKind::UnsupportedValue, declaration.offset, std::string(property),
                "background-size takes auto, cover, contain or 1 to 2 px/% values; "
                "background-position takes 1 to 4 keyword/px/% values; background-repeat takes "
                "repeat-x, repeat-y or 1 to 2 of repeat, space, round, no-repeat (per layer, "
                "comma-separated, at most 8)"});
        }
        return ok;
    }
    // The mask geometry lists (mask_layers.hpp). An invalid list drops the declaration, so the
    // computed value keeps the initial one and the diagnostic names the form.
    if (property == "mask-size" || property == "mask-position" || property == "mask-repeat" ||
        property == "mask-mode" || property == "mask-origin" || property == "mask-clip" ||
        property == "mask-composite") {
        const std::string_view text = trim(value);
        if (detail::has_substitution_function(text)) {
            return true;
        }
        const bool ok = property == "mask-size"       ? parse_mask_size_list(text).has_value()
                        : property == "mask-position" ? parse_mask_position_list(text).has_value()
                        : property == "mask-repeat"   ? parse_mask_repeat_list(text).has_value()
                        : property == "mask-mode"     ? parse_mask_mode_list(text).has_value()
                        : property == "mask-origin"   ? parse_mask_origin_list(text).has_value()
                        : property == "mask-clip"     ? parse_mask_clip_list(text).has_value()
                                                      : parse_mask_composite_list(text).has_value();
        if (!ok) {
            out.push_back(StyleDiagnostic{
                StyleDiagnosticKind::UnsupportedValue, declaration.offset, std::string(property),
                "mask-size takes auto, cover, contain or 1 to 2 px/% values; mask-position takes "
                "1 to 4 keyword/px/% values; mask-repeat takes repeat-x, repeat-y or 1 to 2 of "
                "repeat, space, round, no-repeat; mask-mode takes alpha, luminance or "
                "match-source; mask-origin takes border-box, padding-box or content-box and "
                "mask-clip those "
                "or no-clip; mask-composite takes add, subtract, intersect or exclude (per layer, "
                "comma-separated, at most 8)"});
        }
        return ok;
    }
    if (property == "text-shadow" && has_keyword(value, "inset")) {
        // `text-shadow` has no inset form at all (CSS Text Decoration 3 section 3), so this is a
        // grammar error rather than an unimplemented V1 form; the declaration is dropped.
        out.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset,
                                      std::string(property),
                                      "text-shadow has no inset form; the declaration is ignored"});
        return false;
    }
    if (property == "transform" &&
        (value.find("3d(") != std::string::npos || has_keyword(value, "perspective") ||
         value.find("perspective(") != std::string::npos)) {
        out.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset,
                                      std::string(property),
                                      "3D transform functions are not supported in V1"});
    }
    if (is_ui_misc_property(property)) {
        if (detail::has_substitution_function(value) || ui_misc_value_valid(property, value)) {
            return true;
        }
        out.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset,
                                      std::string(property), ui_misc_message(property)});
        return false;
    }
    if (is_font_misc_property(property)) {
        if (detail::has_substitution_function(value) || font_misc_value_valid(property, value)) {
            return true;
        }
        out.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset,
                                      std::string(property), font_misc_message(property)});
        return false;
    }
    if (is_scroll_snap_property(property)) {
        if (detail::has_substitution_function(value) || scroll_snap_value_valid(property, value)) {
            return true;
        }
        out.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset,
                                      std::string(property), scroll_snap_message(property)});
        return false;
    }
    if (is_text_flow_property(property) && property != "white-space" &&
        property != "text-transform" && property != "text-overflow") {
        if (detail::has_substitution_function(value) || text_flow_value_valid(property, value)) {
            return true;
        }
        out.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset,
                                      std::string(property), text_flow_message(property)});
        return false;
    }
    if (property == "translate" || property == "rotate" || property == "scale") {
        if (detail::has_substitution_function(value) ||
            valid_individual_transform(
                property, detail::fold_constant_math(value).value_or(std::string(value)))) {
            return true;
        }
        out.push_back(StyleDiagnostic{
            StyleDiagnosticKind::UnsupportedValue, declaration.offset, std::string(property),
            "translate takes none or one or two lengths, rotate none or an angle (optionally "
            "after z), scale none or one or two numbers; the 3D forms are not supported in V1"});
        return false;
    }
    if (!is_scroll_style_property(property)) {
        if (!is_grid_value_property(property)) {
            return true;
        }
        // A custom-property reference is substituted after this check; keep the declaration so the
        // computed-value pass can judge the resolved text.
        if (detail::has_substitution_function(value)) {
            return true;
        }
        if (is_supported_grid_value(property, value)) {
            return true;
        }
        out.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset,
                                      std::string(property), grid_value_message(property)});
        return false;
    }
    // A custom-property reference is substituted after this check; keep the declaration so the
    // computed-value pass can judge the resolved text.
    if (detail::has_substitution_function(value)) {
        return true;
    }
    if (scroll_style_value_supported(property, value)) {
        return true;
    }
    out.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset,
                                  std::string(property), scroll_style_message(property)});
    return false;
}

} // namespace tessera::ui::style

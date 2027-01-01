// SPDX-License-Identifier: MIT
//
// The background and mask image grammars (split from property_value_validation.cpp).

#include "property_background_validation.hpp"
#include "tessera/detail/text_util.hpp"
#include "tessera/foundation/value/background_layers.hpp"
#include "tessera/foundation/value/layer_geometry.hpp"
#include "tessera/ui/style/text/list_style.hpp"
#include "tessera/ui/style/values/background_layers_parse.hpp"
#include "tessera/ui/style/values/layer_geometry_parse.hpp"
#include "var/substitution.hpp"

#include <string>

namespace tessera::ui::style {

using tessera::detail::trim;

std::optional<bool> validate_background_value(const Declaration& declaration,
                                              std::string_view property, std::string_view value,
                                              std::vector<StyleDiagnostic>& out) {
    // The layer-list grammar is the one in background_layers.hpp (issue #614): a comma-separated
    // list of `linear-gradient()` and `none`, painted bottom to top. A value outside it keeps the
    // declaration (the paint pass then draws no image) and says why, once. A `var()` reference is
    // substituted after this check, so it is judged on the resolved text instead.
    if (property == "background-image" || property == "mask-image") {
        const std::string_view text = trim(value);
        // One `url()` on its own names an image asset; it is not mixed with gradients.
        const auto url =
            property == "background-image" ? parse_list_style_image(text) : std::nullopt;
        if (!detail::has_substitution_function(text) && !parse_background_layers(text) &&
            !(url && !url->asset.empty())) {
            out.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset,
                                          std::string(property),
                                          "only a comma-separated list of linear-gradient() or "
                                          "radial-gradient() (optionally repeating-, 2 to 8 colour "
                                          "stops) and none is supported, or one url() alone for "
                                          "background-image; no image is painted"});
        }
        return true;
    }
    // `text` clips the background to the node's own glyphs; the other CSS boxes are not supported.
    if (property == "background-clip") {
        const std::string_view text = trim(value);
        if (detail::has_substitution_function(text) || text == "border-box" || text == "text") {
            return true;
        }
        out.push_back(StyleDiagnostic{StyleDiagnosticKind::UnsupportedValue, declaration.offset,
                                      std::string(property),
                                      "background-clip takes border-box or text"});
        return false;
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
    return std::nullopt;
}

} // namespace tessera::ui::style

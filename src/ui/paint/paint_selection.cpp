// SPDX-License-Identifier: MIT

#include "paint_properties.hpp"
#include "paint_selection.hpp"
#include "paint_typed.hpp"

#include <algorithm>
#include <optional>

namespace tessera::ui::paint::detail {

rhi::Color selection_fill(bool selecting, const Node& node, const style::ComputedStyle& style,
                          const PaintContext& context, const rhi::Color& text_color,
                          float opacity) {
    rhi::Color fill = text_color;
    fill.a = 0.35f * opacity;
    if (!selecting || context.styles == nullptr) {
        return fill;
    }
    const std::optional<style::ComputedStyle> selection =
        context.styles->compute_pseudo_element(node, "selection", style);
    if (!selection.has_value() || !selection->contains(style::PropertyRef{"background-color"}.id)) {
        return fill;
    }
    const std::optional<rhi::Color> declared = background_color(*selection, text_color);
    if (!declared.has_value()) {
        return fill;
    }
    fill = *declared;
    fill.a *= opacity;
    return fill;
}

std::optional<rhi::Color> selection_text_color(const Node& node, const style::ComputedStyle& style,
                                               const PaintContext& context,
                                               const rhi::Color& text_color, float opacity) {
    if (context.styles == nullptr) {
        return std::nullopt;
    }
    const std::optional<style::ComputedStyle> selection =
        context.styles->compute_pseudo_element(node, "selection", style);
    if (!selection.has_value()) {
        return std::nullopt;
    }
    // `color` is inherited, so the pseudo style holds the element colour in its own delta whether
    // or not a `::selection` rule declared one, and `contains` cannot tell the two apart. Compare
    // resolved values instead: a declared colour that resolves to something other than the
    // element's (`text_color` has the opacity applied, the declared values here do not, so the
    // comparison is on rgb plus the un-scaled alpha) recolours the glyphs; anything else —
    // undeclared, `currentColor`, or a declaration spelling the element colour — keeps the plain
    // emission byte-identical. Resolving against `text_color` makes a declared `currentColor` the
    // element colour; a declared colour gets the element opacity, mirroring `selection_fill`.
    const std::optional<rhi::Color> declared = color_value(*selection, "color", text_color);
    if (!declared.has_value()) {
        return std::nullopt;
    }
    const rhi::Color element = current_color(style);
    if (declared->r == element.r && declared->g == element.g && declared->b == element.b &&
        declared->a == element.a) {
        return std::nullopt;
    }
    rhi::Color fill = *declared;
    fill.a *= opacity;
    return fill;
}

rhi::Color placeholder_fill(const Node& node, const style::ComputedStyle& style,
                            const PaintContext& context, const rhi::Color& text_color,
                            float opacity) {
    constexpr float kDefaultAlpha = 138.0f / 255.0f;
    rhi::Color fill = text_color;
    fill.a *= kDefaultAlpha;
    if (context.styles == nullptr) {
        return fill;
    }
    const std::optional<style::ComputedStyle> pseudo =
        context.styles->compute_pseudo_element(node, "placeholder", style);
    if (!pseudo.has_value()) {
        return fill;
    }
    if (const std::optional<rhi::Color> declared = color_value(*pseudo, "color", text_color)) {
        fill = *declared;
        fill.a *= opacity;
    }
    fill.a *=
        std::clamp(typed_number(*pseudo, style::PropertyId::Opacity).value_or(1.0f), 0.0f, 1.0f);
    return fill;
}

rhi::Color caret_fill(const style::ComputedStyle& style, const rhi::Color& text_color,
                      float opacity) {
    if (!style.contains(style::PropertyRef{"caret-color"}.id)) {
        return text_color;
    }
    const std::optional<rhi::Color> declared =
        color_value(style, "caret-color", current_color(style));
    if (!declared.has_value()) {
        return text_color;
    }
    rhi::Color fill = *declared;
    fill.a *= opacity;
    return fill;
}

} // namespace tessera::ui::paint::detail

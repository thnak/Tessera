// SPDX-License-Identifier: MIT

#include "paint_properties.hpp"
#include "paint_selection.hpp"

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
    if (!selection.has_value() || !selection->contains("background-color")) {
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

rhi::Color caret_fill(const style::ComputedStyle& style, const rhi::Color& text_color,
                      float opacity) {
    if (!style.contains("caret-color")) {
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

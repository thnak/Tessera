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

} // namespace tessera::ui::paint::detail

// SPDX-License-Identifier: MIT

#include "layout_style.hpp"

#include <string_view>

namespace tessera::ui::layout::detail {

LayoutViewport with_element_font_size(const LayoutViewport& viewport,
                                      const style::ComputedStyle& style) {
    LayoutViewport scoped = viewport;
    // The cascade resolved `font-size` to px (`resolve_font_size`); anything else keeps the root.
    if (const auto typed = style.effective_typed(style::PropertyId::FontSize);
        typed && typed->tag == style::ValueTag::Length && typed->unit == style::Unit::Px) {
        if (typed->as_float() > 0.0f) {
            scoped.font_size = typed->as_float();
        }
    }
    return scoped;
}

} // namespace tessera::ui::layout::detail

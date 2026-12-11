// SPDX-License-Identifier: MIT

// The fit view transform (ADR-135 slices 15/19), split out of flow_figure_paint.cpp so the
// painter stays under the size limit. One implementation serves both painting and the host's
// hit testing, which is what keeps a click resolving through the exact transform that drew.

#include "tessera/ui/figure/flow_figure_painter.hpp"

#include <algorithm>

namespace tessera::ui::figure {

FlowFigureViewTransform flow_figure_view_transform(const CompiledFlowFigure& figure,
                                                   const rhi::Rect& border_box,
                                                   FlowFigureFit fit) noexcept {
    FlowFigureViewTransform view;
    view.origin = {border_box.x, border_box.y};
    if (fit != FlowFigureFit::Contain) {
        return view;
    }
    float scale = 1.0F;
    if (figure.size.width > 0U && figure.size.height > 0U) {
        scale = std::min(border_box.width / static_cast<float>(figure.size.width),
                         border_box.height / static_cast<float>(figure.size.height));
    }
    view.scale = scale;
    view.origin = {
        border_box.x + (border_box.width - static_cast<float>(figure.size.width) * scale) * 0.5F,
        border_box.y + (border_box.height - static_cast<float>(figure.size.height) * scale) * 0.5F};
    return view;
}

} // namespace tessera::ui::figure

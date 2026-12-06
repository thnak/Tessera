// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/rendering/rhi/types.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

// The content transform of a scroll container at paint time: the scroll offset, plus the visual
// overscroll (docs/specs/interaction-defaults-v1.md section 7.1, animation-v1.md section 7).
// Internal to the paint library. Not installed.
namespace tessera::ui::paint::detail {

namespace rhi = tessera::rendering::rhi;

// `translate(-scroll)` for a scroll container at rest. While the container is stretched past an
// edge the content is also scaled about that edge (`stretch`, `platform`) or shifted (`bounce`), so
// it stretches toward the pointer and the edge itself stays put. The container's own box, its
// clip and its scrollbar are not part of the content and are never transformed. Hit testing keeps
// the unstretched geometry: the stretch is at most 12% of the viewport and only lasts while an
// edge is pulled or springing back.
[[nodiscard]] rhi::Mat3 scroll_content_matrix(const Node& node);

// True while `node` is a scroll container stretched past an edge. Its subtree then paints from the
// composed matrix (`PaintScope::interpolated`) instead of the unstretched world bounds.
[[nodiscard]] bool overscrolled(const Node& node);

} // namespace tessera::ui::paint::detail

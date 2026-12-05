// SPDX-License-Identifier: MIT

#pragma once

#include "tessera/ui/paint/paint_pass.hpp"

#include <cstddef>

namespace tessera::ui::paint::detail {

// The image candidates resolved for this node (#1299), or null for a node with no responsive list.
// Passed in rather than resolved here so the paint cache's key and the paint itself read one answer
// (paint_cache_internal.hpp resolves before the cache lookup).
struct ResolvedImageSources {
    const paint::ImageSourceCandidate* candidates = nullptr;
    std::size_t count = 0;
    // The width a `w` descriptor is measured against: `sizes` resolved against the snapshot, else
    // the content-box width (which `paint_image_content` passes because only it knows the box).
    float layout_px = 0.0f;

    [[nodiscard]] bool has_value() const noexcept {
        return candidates != nullptr && count > 0;
    }
};

// The node's content payloads in their fixed order: the embedded vector, the raster image, then the
// owner's NodePaintHook content (issue #1112). All three sit after the node's background/borders
// and inside its active clip, before its children.
void paint_node_payloads(const Node& node, const style::ComputedStyle& style,
                         const rhi::Rect& border_box, float opacity, const PaintContext& context,
                         const ResolvedImageSources& images, PaintSink& sink, PaintStats& stats);

} // namespace tessera::ui::paint::detail

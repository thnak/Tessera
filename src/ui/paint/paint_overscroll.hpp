// SPDX-License-Identifier: MIT

#pragma once

#include "paint_frame.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/paint/paint_pass.hpp"
#include "tessera/ui/scene/node_fwd.hpp"

// The content transform of a scroll container at paint time: the scroll offset, plus the visual
// overscroll (docs/specs/interaction-defaults-v1.md section 7.1, animation-v1.md section 7).
// Internal to the paint library. Not installed.
namespace tessera::ui::paint::detail {

namespace rhi = tessera::rendering::rhi;

// `translate(-scroll)` for a scroll container at rest, times the built-in pinch-zoom scale. While
// the container is stretched past an edge the content is also scaled about that edge (`stretch`,
// `platform`) or shifted (`bounce`), so it stretches toward the pointer and the edge itself stays
// put. The container's own box, its clip and its scrollbar are not part of the content and are
// never transformed. Hit testing applies the same scroll/zoom mapping (`hit_test_local`).
[[nodiscard]] rhi::Mat3 scroll_content_matrix(const Node& node);

// True while `node` is a scroll container whose content is stretched or shifted past an edge
// (`glow` moves nothing). Its subtree then paints from the composed matrix
// (`PaintScope::interpolated`) instead of the unstretched world bounds.
[[nodiscard]] bool overscrolled(const Node& node);

// True when the container paints its content at a built-in pinch-zoom scale other than 1. Its
// subtree composes from `content_world` (the scale is not a translation) and opens a content frame
// so a sink with matrices scales whatever the children emit, glyphs included.
[[nodiscard]] bool zoomed(const Node& node);

// The frame the children of `node` paint in. For an overscrolled container on a sink that applies
// matrices it pushes the content matrix, so the children are laid out unstretched and the sink
// scales whatever they emit, glyphs included; the clip is already in device space and is not
// touched. Otherwise the outer frame is returned unchanged and children keep the stretched
// bounds of `paint_rect`. Close it with `close_content_frame` once the children are painted.
struct ContentFrame {
    Frame frame;
    bool pushed = false;
};
[[nodiscard]] ContentFrame open_content_frame(const Node& node, const rhi::Mat3& content_world,
                                              const Frame& outer, PaintSink& sink,
                                              PaintStats& stats);
void close_content_frame(const ContentFrame& content, PaintSink& sink);

// The `glow` effect: a soft band on the pulled edge, as deep as the pull is far, over the
// children and inside the scroll clip. `rect` is the node's border box in the painted frame.
// Emits nothing at rest.
void paint_scroll_overlays(const Node& node, const rhi::Rect& rect, float opacity, PaintSink& sink,
                           PaintStats& stats);
void paint_overscroll_glow(const Node& node, const rhi::Rect& rect, float opacity, PaintSink& sink,
                           PaintStats& stats);

} // namespace tessera::ui::paint::detail

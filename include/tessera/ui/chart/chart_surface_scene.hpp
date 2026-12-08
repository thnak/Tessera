// SPDX-License-Identifier: MIT
//
// Scene hookup of ChartSurface (issue #1086, docs/specs/chart-line-v1.md section 9): paint it into
// a node's box, publish its accessibility() through the node's aria pairs, and rebuild its texture
// after a device loss. Header-only so it adds no library edge: the surface stays a plain object an
// owner places, and ui::Node does not grow (a new PaintKind would touch paint, damage and hit
// testing).

#pragma once

#include "tessera/rendering/rhi/device.hpp"
#include "tessera/ui/chart/chart_surface.hpp"
#include "tessera/ui/paint/paint_sink.hpp"
#include "tessera/ui/scene/node.hpp"

#include <algorithm>
#include <cstddef>
#include <span>
#include <string>

namespace tessera::ui::chart {

// Draws the surface's raster quads stretched over `box` (absolute device pixels), one
// PaintSink::draw_texture per quad, so a ClippedPaintSink in front clips it to the damage plan like
// any other content. A surface without a texture, an empty box or zero opacity draws nothing.
// Returns the number of quads emitted.
inline std::size_t paint_chart_surface(ChartSurface& surface, const rendering::rhi::Rect& box,
                                       paint::PaintSink& sink, float opacity = 1.0f) {
    rendering::rhi::Texture* texture = surface.texture();
    const float alpha = std::clamp(opacity * surface.opacity(), 0.0f, 1.0f);
    if (texture == nullptr || !(box.width > 0.0f) || !(box.height > 0.0f) || !(alpha > 0.0f) ||
        surface.width() == 0) {
        return 0;
    }
    // Quads are in raster pixels from the chart's left edge; the box may be a different size.
    const float scale = box.width / static_cast<float>(surface.width());
    const ChartRasterQuads quads = surface.quads();
    for (std::uint32_t i = 0; i < quads.count; ++i) {
        const ChartRasterQuad& quad = quads.quads[i];
        paint::TextureDraw draw;
        draw.rect = {box.x + quad.dst_x * scale, box.y, quad.dst_width * scale, box.height};
        draw.texture = texture;
        draw.uv = {quad.u0, 0.0f, quad.u1 - quad.u0, 1.0f};
        draw.tint = {1.0f, 1.0f, 1.0f, alpha};
        sink.draw_texture(draw);
    }
    return quads.count;
}

// Maps accessibility() onto a node: role img, aria-label, and the generated value text as
// aria-description (the builder exposes no value for an image). Node metadata is BORROWED
// (node_metadata.hpp), so this binding owns the strings the node's pairs point at and must outlive
// the node's use of them; it is neither copyable nor movable because the views point into it.
// sync() allocates, so call it when the series changed in a way worth announcing, not per frame.
class ChartAccessibilityBinding final {
public:
    ChartAccessibilityBinding() = default;
    ChartAccessibilityBinding(const ChartAccessibilityBinding&) = delete;
    ChartAccessibilityBinding& operator=(const ChartAccessibilityBinding&) = delete;

    // False when the node's aria pair cap is hit.
    bool sync(Node& node, const ChartSurface& surface) {
        const ChartSurfaceAccessibility a11y = surface.accessibility();
        label_ = a11y.label;
        value_ = a11y.value;
        live_ = a11y.live;
        // The role is a literal (static storage), unlike the strings above.
        node.set_role("img");
        bool ok = true;
        if (!label_.empty()) {
            ok = node.set_aria("aria-label", label_) && ok;
        }
        if (!live_.empty()) {
            // A focused data point is announced through the live region.
            ok = node.set_aria("aria-live", "polite") && ok;
            ok = node.set_aria("aria-valuetext", live_) && ok;
        }
        return node.set_aria("aria-description", value_) && ok;
    }

private:
    std::string label_;
    std::string value_;
    std::string live_;
};

// Device-loss wiring: after Device::recover() (or a replacement device) the owner calls this with
// every live surface. Each gets a fresh texture and a full re-upload on its next update(). Returns
// how many were recreated; a lost device recreates none, so it can be retried next frame.
inline std::size_t restore_chart_surfaces(rendering::rhi::Device& device,
                                          std::span<ChartSurface* const> surfaces) {
    if (device.status() != rendering::rhi::DeviceStatus::Ready) {
        return 0;
    }
    std::size_t restored = 0;
    for (ChartSurface* surface : surfaces) {
        if (surface != nullptr && surface->recreate_texture(device)) {
            ++restored;
        }
    }
    return restored;
}

} // namespace tessera::ui::chart

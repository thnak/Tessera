// SPDX-License-Identifier: MIT
//
// The frame-layers sample scene and its underlay/overlay hooks (ADR-146 landing 4, issue #1850).
// The underlay is an animated full-target clear (a colour that morphs with `phase`) with a moving
// accent band copied into the frame target; the UI paints an opaque card and a translucent panel
// over it; the overlay copies an accent marker on top of everything. Split from main.cpp so the
// scene and the hook record functions are one testable unit.

#pragma once

#include "tessera/app/frame_layer_hook.hpp"
#include "tessera/rendering/rhi/device.hpp"
#include "tessera/rendering/rhi/types.hpp"
#include "tessera/ui/scene/node.hpp"
#include "tessera/ui/scene/paint_data.hpp"
#include "tessera/ui/style/stylesheet/compiled_stylesheet.hpp"

#include <cstdint>
#include <memory>
#include <string_view>

namespace frame_layers {

namespace rhi = tessera::rendering::rhi;

inline constexpr std::uint32_t kWidth = 420;
inline constexpr std::uint32_t kHeight = 280;
inline constexpr std::uint32_t kBand = 56;
inline constexpr std::uint32_t kMarker = 24;

// The underlay's background colour at `phase` in [0, 1): two distinct colours (R and B differ in
// both) so a capture can tell the swapchain's channel order from a single background pixel, and so
// the animated frames never share a background.
[[nodiscard]] inline rhi::Color underlay_color(float phase) noexcept {
    const float t = phase < 0.0f ? 0.0f : (phase > 1.0f ? 1.0f : phase);
    return rhi::Color{0.10f + 0.08f * t, 0.16f - 0.06f * t, 0.30f - 0.04f * t, 1.0f};
}

// The moving band's colour, a bright accent that never matches the background or the UI.
[[nodiscard]] inline rhi::Color band_color(float phase) noexcept {
    const float t = phase < 0.0f ? 0.0f : (phase > 1.0f ? 1.0f : phase);
    return rhi::Color{0.20f, 0.70f + 0.10f * t, 0.85f - 0.10f * t, 1.0f};
}

inline constexpr rhi::Color kMarkerColor{1.0f, 0.45f, 0.10f, 1.0f};
inline constexpr rhi::Color kOpaqueCardColor{0.945f, 0.961f, 0.976f, 1.0f};

// The per-window hook state. `phase` drives the animation; in the windowed mode `animate` is true
// and every recorded frame advances it, while the capture/golden mode freezes it at a chosen
// phase. The two small source targets are created on the first record, never per frame.
struct LayerState {
    std::unique_ptr<rhi::RenderTarget> band;
    std::unique_ptr<rhi::RenderTarget> marker;
    float phase = 0.0f;
    float speed = 0.02f;
    bool animate = false;
    std::uint32_t underlay_calls = 0;
    std::uint32_t overlay_calls = 0;
};

// The underlay: clears the whole frame target to the animated background (it owns the clear on a
// full frame, so the UI pass loads instead of clearing it), then copies a moving accent band into
// the target. A damage-only repaint keeps the undamaged pixels untouched.
void underlay_record(void* user, const tessera::app::FrameLayerContext& context);

// The overlay, after the UI pass: copies an accent marker into the top-right of the presented
// region, proving a second layer drawn over the UI and the underlay.
void overlay_record(void* user, const tessera::app::FrameLayerContext& context);

// `wants_frame`: only the windowed (animating) configuration requests frames; a frozen capture hook
// never does, so a settled static window with it registered still presents zero frames.
bool wants_frame(void* user);

// The scene: a transparent root with the stack, then the opaque card and the translucent panel. The
// card and panel are returned so a capture can sample them after layout.
struct Scene {
    tessera::ui::Node root{9000};
    tessera::ui::Node* card = nullptr;
    tessera::ui::Node* panel = nullptr;

    Scene();

private:
    static void add_label(tessera::ui::Node& parent, tessera::ui::NodeId id, std::string_view text);
};

// The app stylesheet. The opaque card hides the underlay; the translucent panel lets it through.
[[nodiscard]] tessera::ui::style::CompiledStyleSheet stylesheet();

} // namespace frame_layers

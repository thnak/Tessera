// SPDX-License-Identifier: MIT

// The protocol-independent decisions of the Wayland OS-compositor layer backing (ADR-146 section
// 7, landing 5 follow-up, issue #1854).
//
// `window_wayland_compositor.cpp` translates these answers into `wl_surface`/`wl_subsurface`
// requests; keeping the arithmetic here means the mapping is tested on a box with no compositor,
// and a real backend and its fake compositor cannot disagree about rounding or which policy owns
// input. No Wayland header is included: the values are plain integers and `hal` descriptions.

#pragma once

#include "tessera/hal/compositor_layer.hpp"

#include <cmath>
#include <cstdint>
#include <limits>

namespace tessera::hal::detail {

// A layer surface's input region. `Empty` makes the compositor route pointer input to the UI target
// underneath, which is what both pass-through (a video overlay) and UI-owned regions (a decoration
// the engine hit-tests itself) need; `Full` is the input-owning native child.
enum class WaylandInputRegion : std::uint8_t { Empty, Full };

[[nodiscard]] constexpr WaylandInputRegion layer_input_region(LayerHitTestPolicy policy) noexcept {
    return policy == LayerHitTestPolicy::NativeChild ? WaylandInputRegion::Full
                                                     : WaylandInputRegion::Empty;
}

// Wayland buffers are premultiplied by protocol convention; `Opaque` is expressed with the opaque
// region, so both are representable. `Straight` alpha is not (a compositor would double-multiply
// it), so the backend reports the layer unsupported instead of faking the channel order.
[[nodiscard]] constexpr bool supports_alpha_mode(LayerAlphaMode mode) noexcept {
    return mode != LayerAlphaMode::Straight;
}

// `wl_subsurface.set_position` takes integers; the seam carries a float translation. Round to the
// nearest pixel and clamp to the protocol's range so a pathological transform cannot wrap.
struct WaylandLayerPosition {
    std::int32_t x = 0;
    std::int32_t y = 0;

    friend bool operator==(const WaylandLayerPosition&, const WaylandLayerPosition&) = default;
};

[[nodiscard]] inline std::int32_t round_layer_offset(float value) noexcept {
    if (!std::isfinite(value)) {
        return 0;
    }
    const float low = static_cast<float>(std::numeric_limits<std::int32_t>::min());
    const float high = static_cast<float>(std::numeric_limits<std::int32_t>::max());
    if (value <= low) {
        return std::numeric_limits<std::int32_t>::min();
    }
    if (value >= high) {
        return std::numeric_limits<std::int32_t>::max();
    }
    return static_cast<std::int32_t>(std::lround(value));
}

[[nodiscard]] inline WaylandLayerPosition layer_position(const LayerTransform& transform) noexcept {
    return WaylandLayerPosition{round_layer_offset(transform.offset_x_px),
                                round_layer_offset(transform.offset_y_px)};
}

[[nodiscard]] constexpr bool needs_scale(const LayerTransform& transform) noexcept {
    return transform.scale_x != 1.0f || transform.scale_y != 1.0f;
}

// A viewporter destination is a positive size. A zero or negative scale is a flip/degenerate
// transform this protocol cannot express; the backend reports it and leaves the layer at its
// untransformed placement instead of clipping it to a one-pixel surface.
[[nodiscard]] constexpr bool scale_is_expressible(const LayerTransform& transform) noexcept {
    return transform.scale_x > 0.0f && transform.scale_y > 0.0f;
}

// The `wp_viewport.set_destination` size: the layer's buffer extent scaled by the transform.
// Without viewporter a scale cannot be expressed, so the caller asks this only when the protocol is
// bound.
[[nodiscard]] inline LayerExtent layer_destination(LayerExtent extent,
                                                   const LayerTransform& transform) noexcept {
    const double width = static_cast<double>(extent.width) * static_cast<double>(transform.scale_x);
    const double height =
        static_cast<double>(extent.height) * static_cast<double>(transform.scale_y);
    const auto resolve = [](double value) noexcept {
        if (!(value > 0.0)) {
            return std::uint32_t{1};
        }
        if (value >= static_cast<double>(std::numeric_limits<std::uint32_t>::max())) {
            return std::numeric_limits<std::uint32_t>::max();
        }
        const auto rounded = static_cast<std::uint32_t>(std::lround(value));
        return rounded != 0 ? rounded : std::uint32_t{1};
    };
    return LayerExtent{resolve(width), resolve(height)};
}

// `wp_alpha_modifier_surface_v1.set_multiplier` is a 0..UINT32_MAX factor. Only applied when the
// protocol is advertised; a backend without it leaves the layer fully opaque (the seam's
// documented answer), never fails the frame.
[[nodiscard]] inline std::uint32_t alpha_multiplier(float opacity) noexcept {
    if (!std::isfinite(opacity)) {
        // A non-finite opacity is refused by `set_opacity`; keep the layer opaque if one arrives.
        return std::numeric_limits<std::uint32_t>::max();
    }
    constexpr double kMax = static_cast<double>(std::numeric_limits<std::uint32_t>::max());
    const double clamped =
        opacity < 0.0f ? 0.0 : (opacity > 1.0f ? 1.0 : static_cast<double>(opacity));
    const double scaled = clamped * kMax;
    return scaled >= kMax ? std::numeric_limits<std::uint32_t>::max()
                          : static_cast<std::uint32_t>(std::lround(scaled));
}

// Where a subsurface sits in the compositor's stack. Wayland has no explicit z-order value: the
// stack is built with `place_above`/`place_below` relative to the parent surface or a sibling. The
// sort is `(z_order, creation sequence)` ascending, exactly the seam's order. The first entry of
// each band anchors to the parent's plane; later entries in the same band are placed directly above
// their predecessor. Crossing from the below-plane band to the above-plane band must re-anchor to
// the parent: `place_above(previous)` there would insert the layer between the last below-plane
// sibling and the parent's own content, leaving it behind the UI target.
enum class WaylandStackPlacement : std::uint8_t { BelowParent, AboveParent, AbovePrevious };

[[nodiscard]] constexpr WaylandStackPlacement
stack_placement(std::int32_t z_order, bool has_previous, std::int32_t previous_z_order) noexcept {
    const bool below = z_order < kLayerZUiTarget;
    if (!has_previous || below != (previous_z_order < kLayerZUiTarget)) {
        return below ? WaylandStackPlacement::BelowParent : WaylandStackPlacement::AboveParent;
    }
    return WaylandStackPlacement::AbovePrevious;
}

} // namespace tessera::hal::detail

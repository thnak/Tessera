// SPDX-License-Identifier: MIT

// The protocol-independent Wayland layer decisions (ADR-146 section 7, landing 5 follow-up, issue
// #1854): input region by hit-test policy, representable alpha modes, pixel rounding of the
// transform, viewporter destination, alpha multiplier and the subsurface stack anchor. No
// compositor, no Wayland header, no wall clock.

#include "tessera/testing/err_stream.hpp"
#include "window_wayland_layer_plan.hpp"

#include <cstdint>
#include <limits>

namespace {

using namespace tessera::hal;
using namespace tessera::hal::detail;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "wayland_layer_plan: " << message << "\n";
        ++failures;
    }
    return condition;
}

void input_region_follows_the_hit_test_policy() {
    expect(layer_input_region(LayerHitTestPolicy::PassThrough) == WaylandInputRegion::Empty,
           "pass-through routes input to the UI target (an empty region)");
    expect(layer_input_region(LayerHitTestPolicy::UiOwnedRegion) == WaylandInputRegion::Empty,
           "a UI-owned region keeps input in the parent");
    expect(layer_input_region(LayerHitTestPolicy::NativeChild) == WaylandInputRegion::Full,
           "a native child owns the whole surface's input");
}

void straight_alpha_is_not_representable() {
    expect(supports_alpha_mode(LayerAlphaMode::Opaque), "opaque is representable");
    expect(supports_alpha_mode(LayerAlphaMode::Premultiplied),
           "premultiplied is Wayland's buffer convention");
    expect(!supports_alpha_mode(LayerAlphaMode::Straight),
           "straight alpha is reported unsupported, never faked");
}

void transform_rounds_to_protocol_pixels() {
    LayerTransform transform;
    transform.offset_x_px = 10.5f;
    transform.offset_y_px = -4.4f;
    expect(layer_position(transform) == WaylandLayerPosition{11, -4},
           "the translation rounds to the nearest pixel");

    transform.offset_x_px = 1.0e30f;
    transform.offset_y_px = -1.0e30f;
    const WaylandLayerPosition clamped = layer_position(transform);
    expect(clamped.x == std::numeric_limits<std::int32_t>::max(),
           "a huge positive offset clamps instead of wrapping");
    expect(clamped.y == std::numeric_limits<std::int32_t>::min(),
           "a huge negative offset clamps instead of wrapping");

    expect(!needs_scale(LayerTransform{}), "an identity transform needs no viewporter");
    transform = LayerTransform{};
    transform.scale_y = 1.5f;
    expect(needs_scale(transform), "a non-unit scale needs viewporter");
    expect(scale_is_expressible(transform), "a positive scale is expressible");
    transform.scale_x = 0.0f;
    expect(!scale_is_expressible(transform),
           "a zero scale is not a viewporter destination (never clip to one pixel)");
    transform = LayerTransform{};
    transform.scale_y = -2.0f;
    expect(!scale_is_expressible(transform), "a negative scale is a flip the protocol cannot make");
}

void destination_scales_the_buffer_extent() {
    LayerTransform transform;
    transform.scale_x = 2.0f;
    transform.scale_y = 0.5f;
    const LayerExtent destination = layer_destination(LayerExtent{64, 32}, transform);
    expect(destination == LayerExtent{128, 16}, "the destination is extent times scale");

    transform.scale_x = 0.001f;
    const LayerExtent tiny = layer_destination(LayerExtent{4, 4}, transform);
    expect(tiny.width == 1, "a destination never collapses to zero");

    const LayerExtent identity = layer_destination(LayerExtent{30, 20}, LayerTransform{});
    expect(identity == LayerExtent{30, 20}, "an identity transform keeps the extent");
}

void alpha_multiplier_maps_to_the_protocol_range() {
    expect(alpha_multiplier(1.0f) == std::numeric_limits<std::uint32_t>::max(),
           "fully opaque is the protocol maximum");
    expect(alpha_multiplier(0.0f) == 0, "fully transparent is zero");
    expect(alpha_multiplier(-1.0f) == 0, "a negative opacity clamps to zero");
    expect(alpha_multiplier(2.0f) == std::numeric_limits<std::uint32_t>::max(),
           "an opacity above one clamps to one");
    const std::uint32_t half = alpha_multiplier(0.5f);
    expect(half > 2147483647u && half < 2147483649u, "one half maps to the middle of the range");
}

void stack_anchor_orders_around_the_ui_target() {
    expect(stack_placement(-1, false, 0) == WaylandStackPlacement::BelowParent,
           "a negative z-order anchors below the UI target");
    expect(stack_placement(kLayerZUiTarget, false, 0) == WaylandStackPlacement::AboveParent,
           "the UI plane anchors above the parent's own content");
    expect(stack_placement(4, false, 0) == WaylandStackPlacement::AboveParent,
           "a positive z-order anchors above the UI target");
    expect(stack_placement(-2, true, -1) == WaylandStackPlacement::AbovePrevious,
           "a later below-plane entry stacks directly above its predecessor");
    expect(stack_placement(2, true, 0) == WaylandStackPlacement::AbovePrevious,
           "a later above-plane entry stacks directly above its predecessor");
    // Crossing the UI plane must re-anchor to the parent. Placing the UI-plane layer above the last
    // below-plane sibling would leave it behind the parent's content.
    expect(stack_placement(0, true, -1) == WaylandStackPlacement::AboveParent,
           "the first above-plane entry re-anchors to the parent");
    expect(stack_placement(3, true, -7) == WaylandStackPlacement::AboveParent,
           "a positive layer after a negative band re-anchors to the parent");
}

} // namespace

int main() {
    input_region_follows_the_hit_test_policy();
    straight_alpha_is_not_representable();
    transform_rounds_to_protocol_pixels();
    destination_scales_the_buffer_extent();
    alpha_multiplier_maps_to_the_protocol_range();
    stack_anchor_orders_around_the_ui_target();
    if (failures != 0) {
        tessera::testing::err() << "wayland_layer_plan: " << failures << " failure(s)\n";
        return 1;
    }
    tessera::testing::out() << "wayland_layer_plan: ok\n";
    return 0;
}

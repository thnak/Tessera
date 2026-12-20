// SPDX-License-Identifier: MIT

// The OS-compositor layer seam on the deterministic fake platform (ADR-146 section 4, landing 5,
// issue #1854). It pins the contract every real backend must meet: the description round-trips, the
// z-order is `(z_order, creation sequence)` ascending, a hidden layer never presents, opacity and
// transforms validate, hit-test policy is explicit, tearing a layer down destroys its OS object,
// and a device loss makes the next present recreate the target exactly once. No OS, no GPU, no
// wall clock.

#include "tessera/hal/manual_compositor.hpp"
#include "tessera/hal/manual_platform.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/testing/err_stream.hpp"

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <span>
#include <vector>

namespace {

using namespace tessera::hal;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "compositor_layer: " << message << "\n";
        ++failures;
    }
    return condition;
}

// The seam takes the parent window only to associate the layer with its surface; the fake records
// the association implicitly through creation order.
class StubWindow final : public Window {
public:
    [[nodiscard]] WindowMetrics metrics() const override {
        return WindowMetrics{};
    }
    std::size_t poll_events(std::span<WindowEvent>) override {
        return 0;
    }
    void show() override {}
    void hide() override {}
    void request_redraw() override {}
    void close() override {}
};

CompositorLayerDesc layer_desc(std::uint32_t width = 64, std::uint32_t height = 32,
                               std::int32_t z_order = kLayerZUiTarget) {
    CompositorLayerDesc desc;
    desc.extent = LayerExtent{width, height};
    desc.z_order = z_order;
    return desc;
}

void default_description_and_platform_access() {
    ManualPlatform platform(PlatformDesc{});
    expect(platform.compositor() != nullptr, "a manual platform owns a compositor");
    expect(platform.compositor() == &platform.manual_compositor(),
           "compositor() and manual_compositor() name the same object");

    StubWindow window;
    auto created = platform.compositor()->create_layer(window, layer_desc());
    expect(created.has_value(), "a valid description creates a layer");
    if (!created) {
        return;
    }
    CompositorLayer& layer = **created;
    expect(layer.id().valid(), "the layer has a valid id");
    expect(layer.desc().extent == LayerExtent{64, 32}, "the extent round-trips");
    expect(layer.desc().alpha == LayerAlphaMode::Opaque, "opaque is the default alpha mode");
    expect(layer.desc().z_order == kLayerZUiTarget, "the UI target plane is the default z-order");
    expect(layer.desc().hit_test == LayerHitTestPolicy::PassThrough,
           "pass-through is the default hit-test policy");
    expect(layer.desc().visible, "a new layer is visible");
    expect(layer.desc().opacity == 1.0f, "a new layer is fully opaque");
    expect(layer.present_handle().window != nullptr,
           "a live layer exposes a native presentation handle");
    expect(platform.manual_compositor().layer_count() == 1, "the compositor stores the layer");
}

void z_order_is_signed_and_ties_break_by_creation() {
    ManualPlatform platform(PlatformDesc{});
    StubWindow window;
    Compositor& compositor = *platform.compositor();
    auto a = compositor.create_layer(window, layer_desc(8, 8, 2));
    auto b = compositor.create_layer(window, layer_desc(8, 8, -1));
    auto c = compositor.create_layer(window, layer_desc(8, 8, kLayerZUiTarget));
    auto d = compositor.create_layer(window, layer_desc(8, 8, 2));
    expect(a && b && c && d, "four layers are created");
    if (!(a && b && c && d)) {
        return;
    }
    // Below the UI target first, then the plane itself, then above it; equal z keeps creation
    // order.
    const std::vector<LayerId> expected{(*b)->id(), (*c)->id(), (*a)->id(), (*d)->id()};
    expect(platform.manual_compositor().order() == expected,
           "z-order is (z_order, creation sequence) ascending");

    (*a)->set_z_order(-2);
    const std::vector<LayerId> after{(*a)->id(), (*b)->id(), (*c)->id(), (*d)->id()};
    expect(platform.manual_compositor().order() == after, "a z-order change re-sorts the stack");
    expect(platform.manual_compositor().find((*a)->id())->desc.z_order == -2,
           "the changed z-order is visible in the store");

    const auto calls = platform.manual_compositor().calls();
    expect(!calls.empty() && calls.back().kind == LayerCallKind::SetZOrder &&
               calls.back().integer == -2,
           "the z-order change is recorded");
}

void lifecycle_creates_and_destroys() {
    ManualPlatform platform(PlatformDesc{});
    StubWindow window;
    Compositor& compositor = *platform.compositor();
    ManualCompositor& recorder = platform.manual_compositor();

    auto layer = compositor.create_layer(window, layer_desc());
    expect(layer.has_value(), "the layer is created");
    if (!layer) {
        return;
    }
    const LayerId id = (*layer)->id();
    expect(id.value == 1, "ids are deterministic and start at one");
    auto second = compositor.create_layer(window, layer_desc());
    expect(second.has_value(), "a second layer has its own id");
    if (!second) {
        return;
    }
    expect((*second)->id() != id, "layer ids are distinct");
    expect(recorder.create_count() == 2, "creation is counted");

    (*layer).reset();
    expect(recorder.layer_count() == 1, "destroying a layer removes it from the store");
    expect(recorder.destroy_count() == 1, "destruction is counted");
    expect(recorder.find(id) == nullptr, "a destroyed layer is no longer found");
    const auto calls = recorder.calls();
    expect(!calls.empty() && calls.back().kind == LayerCallKind::Destroy &&
               calls.back().layer == id,
           "destruction is recorded with the layer id");

    recorder.set_max_layers(1);
    const auto refused = compositor.create_layer(window, layer_desc());
    expect(!refused && refused.error() == CompositorError::OutOfLayers,
           "a full layer table refuses creation");
    const auto invalid = compositor.create_layer(window, layer_desc(0, 32));
    expect(!invalid && invalid.error() == CompositorError::InvalidExtent,
           "a zero extent is refused");
}

void visibility_opacity_transform_and_hit_test() {
    ManualPlatform platform(PlatformDesc{});
    StubWindow window;
    auto created = platform.compositor()->create_layer(window, layer_desc());
    expect(created.has_value(), "the layer is created");
    if (!created) {
        return;
    }
    CompositorLayer& layer = **created;
    ManualCompositor& recorder = platform.manual_compositor();

    layer.set_visible(false);
    layer.present();
    expect(recorder.present_count() == 0, "a hidden layer presents nothing");
    const auto hidden_calls = recorder.calls();
    expect(!hidden_calls.empty() && hidden_calls.back().kind == LayerCallKind::PresentSkippedHidden,
           "a hidden present is recorded as skipped");

    layer.set_visible(true);
    layer.present();
    expect(recorder.present_count() == 1, "a visible layer presents once");
    expect(recorder.find(layer.id())->present_count == 1, "the per-layer present count matches");

    expect(layer.set_opacity(2.0f) && layer.desc().opacity == 1.0f,
           "opacity above one clamps to one");
    expect(layer.set_opacity(-0.5f) && layer.desc().opacity == 0.0f,
           "opacity below zero clamps to zero");
    const float nan = std::numeric_limits<float>::quiet_NaN();
    expect(!layer.set_opacity(nan), "a non-finite opacity is refused");
    expect(layer.desc().opacity == 0.0f, "a refused opacity leaves the last value in place");
    expect(layer.set_opacity(0.25f) && layer.desc().opacity == 0.25f,
           "a valid opacity round-trips");

    LayerTransform transform;
    transform.offset_x_px = 10.0f;
    transform.offset_y_px = -4.0f;
    transform.scale_x = 2.0f;
    transform.scale_y = 0.5f;
    expect(layer.set_transform(transform) && layer.desc().transform == transform,
           "a transform round-trips");
    const float infinity = std::numeric_limits<float>::infinity();
    transform.scale_x = infinity;
    expect(!layer.set_transform(transform), "a non-finite transform is refused");
    expect(layer.desc().transform.scale_x == 2.0f, "a refused transform leaves the last one");

    layer.set_hit_test_policy(LayerHitTestPolicy::NativeChild);
    expect(layer.desc().hit_test == LayerHitTestPolicy::NativeChild,
           "the hit-test policy round-trips");
    layer.set_hit_test_policy(LayerHitTestPolicy::UiOwnedRegion);
    expect(layer.desc().hit_test == LayerHitTestPolicy::UiOwnedRegion,
           "each hit-test policy is expressible");

    expect(layer.set_extent(LayerExtent{128, 64}), "a resize succeeds");
    expect(layer.desc().extent == LayerExtent{128, 64}, "a resize round-trips");
    expect(!layer.set_extent(LayerExtent{}), "a zero resize is refused");
    expect(layer.desc().extent == LayerExtent{128, 64}, "a refused resize leaves the last extent");
}

void idle_presents_nothing() {
    ManualPlatform platform(PlatformDesc{});
    StubWindow window;
    auto created = platform.compositor()->create_layer(window, layer_desc());
    expect(created.has_value(), "the layer is created");
    if (!created) {
        return;
    }
    // Registration and updates are not a frame: only an explicit present presents, so a settled
    // window with a registered layer keeps the zero-present idle rule.
    expect((*created)->set_opacity(0.5f), "the opacity update is valid");
    (*created)->set_z_order(3);
    expect(platform.manual_compositor().present_count() == 0,
           "registering and updating a layer presents nothing");
    (*created)->present();
    expect(platform.manual_compositor().present_count() == 1, "an explicit present presents once");
}

void device_loss_recreates_once() {
    ManualPlatform platform(PlatformDesc{});
    StubWindow window;
    auto created = platform.compositor()->create_layer(window, layer_desc());
    expect(created.has_value(), "the layer is created");
    if (!created) {
        return;
    }
    CompositorLayer& layer = **created;
    ManualCompositor& recorder = platform.manual_compositor();

    layer.present();
    expect(layer.present_handle().window != nullptr, "the live handle is valid before the loss");
    expect(recorder.recreate_count() == 0, "a healthy layer never recreates");

    layer.device_lost();
    expect(layer.present_handle().window == nullptr,
           "a lost device invalidates the presentation handle");
    expect(recorder.find(layer.id())->needs_recreate, "the layer records that it needs recreation");
    expect(recorder.recreate_count() == 0, "recreation is lazy, not part of the loss signal");

    layer.present();
    expect(recorder.recreate_count() == 1, "the next present recreates the target once");
    expect(layer.present_handle().window != nullptr, "the recreated handle is valid");
    expect(recorder.present_count() == 2, "the frame that recreated also presented");

    layer.present();
    expect(recorder.recreate_count() == 1, "a later present does not recreate again");
}

} // namespace

int main() {
    default_description_and_platform_access();
    z_order_is_signed_and_ties_break_by_creation();
    lifecycle_creates_and_destroys();
    visibility_opacity_transform_and_hit_test();
    idle_presents_nothing();
    device_loss_recreates_once();
    if (failures != 0) {
        tessera::testing::err() << "compositor_layer: " << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}

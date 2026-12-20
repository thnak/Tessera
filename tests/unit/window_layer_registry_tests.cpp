// SPDX-License-Identifier: MIT

// The window-side OS-layer registry (ADR-146 section 4, landing 5, issue #1854). It owns the layer
// objects the window created, asks for a frame only when a visible layer changed, presents exactly
// the dirty layers in the seam's deterministic order after the UI target, and turns a device loss
// into one lazy recreation per layer. No OS, no GPU, no wall clock.

#include "tessera/hal/manual_platform.hpp"
#include "tessera/testing/err_stream.hpp"
#include "window_layer_registry.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace {

using namespace tessera::hal;

int failures = 0;

bool expect(bool condition, const char* message) {
    if (!condition) {
        tessera::testing::err() << "window_layer_registry: " << message << "\n";
        ++failures;
    }
    return condition;
}

CompositorLayerDesc layer_desc(std::uint32_t width = 32, std::uint32_t height = 16,
                               std::int32_t z_order = kLayerZUiTarget) {
    CompositorLayerDesc desc;
    desc.extent = LayerExtent{width, height};
    desc.z_order = z_order;
    return desc;
}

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

struct Fixture {
    Fixture()
        : platform(PlatformDesc{}),
          compositor(platform.manual_compositor()) {}

    ManualPlatform platform;
    ManualCompositor& compositor;
    StubWindow window;
    tessera::app::detail::WindowLayerRegistry registry;
};

std::unique_ptr<CompositorLayer> create(Fixture& fixture, const CompositorLayerDesc& desc) {
    auto layer = fixture.compositor.create_layer(fixture.window, desc);
    if (!layer) {
        return nullptr;
    }
    return std::move(*layer);
}

void idle_presents_nothing() {
    Fixture fixture;
    expect(!fixture.registry.wants_frame(), "an empty stack requests no frame");
    expect(fixture.registry.present_dirty() == 0, "an empty stack presents nothing");

    auto layer = create(fixture, layer_desc());
    expect(layer != nullptr, "the layer is created");
    if (layer == nullptr) {
        return;
    }
    const LayerId id = fixture.registry.add(std::move(layer));
    expect(id.valid(), "the registry returns the layer id");
    expect(fixture.registry.wants_frame(), "a new layer asks for the frame that first shows it");
    expect(fixture.registry.present_dirty() == 1, "the first frame presents it");
    expect(!fixture.registry.wants_frame(), "a presented layer no longer asks for a frame");
    expect(fixture.registry.present_dirty() == 0, "a settled stack presents nothing again");
    expect(fixture.compositor.present_count() == 1, "exactly one layer present was recorded");
    expect(fixture.registry.mark_dirty(id), "marking a known layer succeeds");
    expect(fixture.registry.wants_frame(), "a content change requests a frame");
}

void lifecycle_is_owned_by_the_registry() {
    Fixture fixture;
    auto first = create(fixture, layer_desc());
    auto second = create(fixture, layer_desc());
    expect(first != nullptr && second != nullptr, "two layers are created");
    if (first == nullptr || second == nullptr) {
        return;
    }
    const LayerId first_id = fixture.registry.add(std::move(first));
    const LayerId second_id = fixture.registry.add(std::move(second));
    expect(fixture.registry.size() == 2, "both layers are owned");
    expect(fixture.registry.find(first_id) != nullptr, "the first layer is found");
    expect(fixture.registry.find(LayerId{99}) == nullptr, "an unknown id is not found");
    expect(!fixture.registry.remove(LayerId{99}), "removing an unknown id fails");

    expect(fixture.registry.remove(first_id), "removing a known id succeeds");
    expect(fixture.registry.size() == 1, "the layer leaves the stack");
    expect(fixture.registry.find(first_id) == nullptr, "the removed layer is gone");
    expect(fixture.compositor.destroy_count() == 1,
           "removing the layer destroys its OS object once");
    expect(fixture.compositor.layer_count() == 1, "the other layer is untouched");
    expect(second_id.valid(), "the surviving layer keeps its id");
}

void present_order_is_z_then_creation() {
    Fixture fixture;
    auto above_a = create(fixture, layer_desc(8, 8, 2));
    auto below = create(fixture, layer_desc(8, 8, -1));
    auto plane = create(fixture, layer_desc(8, 8, kLayerZUiTarget));
    auto above_b = create(fixture, layer_desc(8, 8, 2));
    expect(above_a && below && plane && above_b, "four layers are created");
    if (!(above_a && below && plane && above_b)) {
        return;
    }
    const LayerId a = fixture.registry.add(std::move(above_a));
    const LayerId b = fixture.registry.add(std::move(below));
    const LayerId c = fixture.registry.add(std::move(plane));
    const LayerId d = fixture.registry.add(std::move(above_b));

    expect(fixture.registry.order() == std::vector<LayerId>{b, c, a, d},
           "the stack order is (z_order, creation sequence) ascending");
    expect(fixture.registry.present_dirty() == 4, "all four dirty layers present");
    const auto calls = fixture.compositor.calls();
    std::vector<LayerId> presents;
    for (const LayerCall& call : calls) {
        if (call.kind == LayerCallKind::Present) {
            presents.push_back(call.layer);
        }
    }
    expect(presents == std::vector<LayerId>{b, c, a, d}, "the present order follows the stack");

    // A change to one layer presents only that layer, still at its place in the order.
    expect(fixture.registry.mark_dirty(a), "the above-plane layer can be marked");
    expect(fixture.registry.present_dirty() == 1, "one dirty layer presents once");
    const auto after = fixture.compositor.calls();
    expect(!after.empty() && after.back().kind == LayerCallKind::Present && after.back().layer == a,
           "the changed layer is the one presented");
}

void visibility_and_opacity_follow_the_layer() {
    Fixture fixture;
    auto layer = create(fixture, layer_desc());
    expect(layer != nullptr, "the layer is created");
    if (layer == nullptr) {
        return;
    }
    const LayerId id = fixture.registry.add(std::move(layer));
    (void)fixture.registry.present_dirty();
    expect(!fixture.registry.wants_frame(), "the presented layer settled");

    CompositorLayer* live = fixture.registry.find(id);
    expect(live != nullptr, "the live layer is reachable for updates");
    if (live == nullptr) {
        return;
    }
    live->set_visible(false);
    expect(!fixture.registry.mark_dirty(id), "a hidden layer cannot be marked");
    expect(!fixture.registry.wants_frame(), "a hidden layer requests no frame");
    expect(fixture.registry.dirty_count() == 0, "a hidden layer is never dirty");
    expect(fixture.registry.present_dirty() == 0, "a hidden layer presents nothing");

    live->set_visible(true);
    expect(fixture.registry.mark_dirty(id), "a visible layer can be marked again");
    expect(fixture.registry.wants_frame(), "the visible change requests a frame");
    expect(live->set_opacity(0.5f) && live->desc().opacity == 0.5f,
           "opacity is applied through the layer seam");
    expect(fixture.registry.present_dirty() == 1, "the visible layer presents");

    // A hidden layer whose mark was dropped must not present through the registry.
    live->set_visible(false);
    (void)fixture.registry.mark_dirty(id);
    expect(fixture.compositor.present_count() == 2, "no hidden present reached the compositor");
}

void device_loss_recreates_each_layer_once() {
    Fixture fixture;
    auto first = create(fixture, layer_desc());
    auto second = create(fixture, layer_desc(8, 8, 3));
    expect(first != nullptr && second != nullptr, "two layers are created");
    if (first == nullptr || second == nullptr) {
        return;
    }
    (void)fixture.registry.add(std::move(first));
    (void)fixture.registry.add(std::move(second));
    (void)fixture.registry.present_dirty();
    expect(fixture.compositor.recreate_count() == 0, "healthy layers never recreate");

    fixture.registry.device_lost();
    expect(fixture.registry.wants_frame(), "the loss asks for the frame that recreates the layers");
    expect(fixture.registry.present_dirty() == 2, "both layers present on the recovery frame");
    expect(fixture.compositor.recreate_count() == 2, "each layer recreated exactly once");
    expect(!fixture.registry.wants_frame(), "the recovered stack settles");
    expect(fixture.registry.present_dirty() == 0, "a later frame does not recreate again");
    expect(fixture.compositor.recreate_count() == 2, "recreation stayed at one per layer");
}

} // namespace

int main() {
    idle_presents_nothing();
    lifecycle_is_owned_by_the_registry();
    present_order_is_z_then_creation();
    visibility_and_opacity_follow_the_layer();
    device_loss_recreates_each_layer_once();
    if (failures != 0) {
        tessera::testing::err() << "window_layer_registry: " << failures << " failure(s)\n";
        return 1;
    }
    return 0;
}

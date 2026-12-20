// SPDX-License-Identifier: MIT

// The Wayland OS-compositor layer backing, deterministically (ADR-146 section 7, landing 5
// follow-up, issue #1854): the real client code talks to the in-process fake compositor, which
// records the wl_subsurface protocol it sent. No panel, no session, no GPU.
//
// The assertions are the seam's Wayland contract: a child surface/subsurface per layer, position
// from the transform, synchronized commits, an input region from the hit-test policy, the opaque
// region for an opaque layer, the `(z_order, creation)` stack, a null-buffer commit when hidden,
// and a present that commits only its own layer. Straight alpha is refused rather than faked.

#include "harness/fake_wayland_compositor.hpp"
#include "tessera/hal/platform.hpp"
#include "tessera/hal/window.hpp"
#include "tessera/testing/err_stream.hpp"
#include "window_wayland_compositor.hpp"

#include <cstdint>
#include <cstdlib>
#include <memory>
#include <string>
#include <unistd.h>
#include <wayland-client.h>

namespace {

using tessera::hal::CompositorError;
using tessera::hal::CompositorLayer;
using tessera::hal::CompositorLayerDesc;
using tessera::hal::LayerAlphaMode;
using tessera::hal::LayerExtent;
using tessera::hal::LayerHitTestPolicy;
using tessera::hal::LayerTransform;

int failures = 0;

bool expect(bool condition, const std::string& message) {
    if (!condition) {
        tessera::testing::err() << "window_wayland_layers_fake: " << message << "\n";
        ++failures;
    }
    return condition;
}

struct Fixture {
    Fixture()
        : socket("tessera-wl-layers-" + std::to_string(getpid())) {}

    void roundtrip(tessera::hal::Window& window) {
        auto* display = static_cast<wl_display*>(window.native_handle().display);
        if (display == nullptr || wl_display_roundtrip(display) < 0) {
            expect(false, "the layer requests reach the compositor without a protocol error");
        }
    }

    std::string socket;
};

CompositorLayerDesc opaque_layer() {
    CompositorLayerDesc desc;
    desc.extent = LayerExtent{64, 32};
    desc.alpha = LayerAlphaMode::Opaque;
    desc.z_order = 2;
    desc.hit_test = LayerHitTestPolicy::PassThrough;
    desc.transform.offset_x_px = 10.5f;
    desc.transform.offset_y_px = -4.4f;
    return desc;
}

CompositorLayerDesc native_child_layer() {
    CompositorLayerDesc desc;
    desc.extent = LayerExtent{16, 8};
    desc.alpha = LayerAlphaMode::Premultiplied;
    desc.z_order = -1;
    desc.hit_test = LayerHitTestPolicy::NativeChild;
    return desc;
}

void exercise(tessera::hal::Platform& platform, tessera::hal::Window& window,
              fake_wayland::FakeCompositor& fake, Fixture& fixture) {
    using tessera::hal::LayerId;

    tessera::hal::Compositor* compositor = platform.compositor();
    if (!expect(compositor != nullptr, "a Wayland platform reports its compositor")) {
        return;
    }
    const auto capabilities = tessera::hal::detail::wayland_compositor_capabilities(*compositor);
    expect(capabilities.subcompositor, "the fake compositor advertises wl_subcompositor");
    expect(!capabilities.alpha_modifier,
           "the fake compositor does not advertise wp_alpha_modifier_v1");

    auto layer_a = compositor->create_layer(window, opaque_layer());
    auto layer_b = compositor->create_layer(window, native_child_layer());
    if (!expect(layer_a.has_value(), "an opaque pass-through layer creates") ||
        !expect(layer_b.has_value(), "a premultiplied native-child layer creates")) {
        return;
    }
    expect((*layer_a)->id() != (*layer_b)->id(), "layer ids are distinct");
    expect((*layer_a)->present_handle().window != window.native_handle().window,
           "the layer has its own wl_surface, not the window's");
    expect((*layer_a)->present_handle().display == window.native_handle().display,
           "the layer presents through the platform's shared display");
    expect((*layer_a)->desc().extent == LayerExtent{64, 32}, "the extent round-trips");

    // Unsupported/refused descriptions are honest, never faked.
    CompositorLayerDesc straight = opaque_layer();
    straight.alpha = LayerAlphaMode::Straight;
    const auto refused = compositor->create_layer(window, straight);
    expect(!refused && refused.error() == CompositorError::Unsupported,
           "straight alpha is unsupported instead of mis-rendered");
    CompositorLayerDesc empty = opaque_layer();
    empty.extent = LayerExtent{0, 32};
    const auto invalid = compositor->create_layer(window, empty);
    expect(!invalid && invalid.error() == CompositorError::InvalidExtent,
           "a zero extent is refused");

    fixture.roundtrip(window);
    expect(fake.layers().layer_count() == 2, "two child subsurfaces exist on the compositor side");
    const auto created = fake.layers().snapshot();
    if (!expect(created.size() == 2, "both layers are recorded")) {
        return;
    }
    // The recorder sees them in creation order: A then B.
    expect(created[0].synchronous, "A is a synchronized subsurface");
    expect(created[0].position_x == 11 && created[0].position_y == -4,
           "A's position comes from the rounded transform");
    expect(created[0].has_input_region && created[0].input_region_empty,
           "pass-through gives A an empty input region");
    expect(created[0].has_opaque_region && created[0].opaque_rects == 1,
           "opaque alpha gives A a full-surface opaque region");
    expect(created[1].synchronous, "B is a synchronized subsurface");
    expect(created[1].has_input_region && !created[1].input_region_empty,
           "a native child owns the whole input region");
    expect(!created[1].has_opaque_region, "premultiplied alpha sets no opaque region");
    expect(created[1].position_x == 0 && created[1].position_y == 0,
           "an untransformed layer stays at the origin");

    // A presents after the UI target: it commits its own child surface and the parent, never B's
    // content. The stack is B (below the UI plane) then A (above B).
    (*layer_a)->present();
    fixture.roundtrip(window);
    auto after_a = fake.layers().snapshot();
    if (!expect(after_a.size() == 2, "both layers are still recorded")) {
        return;
    }
    expect(after_a[0].commits == 1, "presenting A commits its own child once");
    expect(after_a[1].commits == 0, "presenting A does not commit B's content");
    expect(after_a[1].placement == fake_wayland::FakeLayerPlacement::BelowParent,
           "a negative z-order places the layer below the parent");
    expect(after_a[0].placement == fake_wayland::FakeLayerPlacement::AboveParent,
           "the first above-plane layer re-anchors to the parent, not the below-plane sibling");

    // Hiding commits a null buffer and destroys the presented content.
    (*layer_a)->set_visible(false);
    fixture.roundtrip(window);
    auto hidden = fake.layers().snapshot();
    expect(hidden.size() == 2 && hidden[0].null_buffer_commits == 1,
           "hiding the layer commits a null buffer");
    expect(hidden[1].commits == 0, "hiding A does not commit B's content");
    const std::uint64_t hidden_commits = hidden[0].commits;
    (*layer_a)->present();
    fixture.roundtrip(window);
    auto hidden_present = fake.layers().snapshot();
    expect(hidden_present.size() == 2 && hidden_present[0].commits == hidden_commits,
           "a hidden layer presents nothing");

    // Showing it again makes the next present commit its own child once more.
    (*layer_a)->set_visible(true);
    (*layer_a)->present();
    fixture.roundtrip(window);
    auto visible = fake.layers().snapshot();
    expect(visible.size() == 2 && visible[0].commits == hidden_commits + 1,
           "a visible layer presents its own content again");

    // A z-order change re-derives the stack: A is now the first entry (above the parent) and B is
    // placed above A.
    (*layer_b)->set_z_order(5);
    (*layer_b)->present();
    fixture.roundtrip(window);
    auto reordered = fake.layers().snapshot();
    expect(reordered.size() == 2 &&
               reordered[0].placement == fake_wayland::FakeLayerPlacement::AboveParent,
           "the lowest remaining z-order anchors above the parent");
    expect(reordered.size() == 2 &&
               reordered[1].placement == fake_wayland::FakeLayerPlacement::AboveLayer &&
               reordered[1].placement_target == 0,
           "a later z-order is placed above the previous layer");

    // Validation is the seam's: a rejected extent keeps the last one, opacity clamps and a
    // non-finite value is refused. Without alpha-modifier the layer stays opaque at the compositor,
    // which the seam documents rather than failing the frame.
    expect(!(*layer_a)->set_extent(LayerExtent{0, 32}), "a zero extent is refused");
    expect((*layer_a)->desc().extent == LayerExtent{64, 32}, "the refused extent left the old one");
    expect((*layer_a)->set_opacity(0.5f) && (*layer_a)->desc().opacity == 0.5f,
           "opacity round-trips even where the compositor cannot apply it");
    expect((*layer_a)->set_opacity(2.0f) && (*layer_a)->desc().opacity == 1.0f,
           "opacity above one clamps");
    expect((*layer_a)->set_opacity(-1.0f) && (*layer_a)->desc().opacity == 0.0f,
           "opacity below zero clamps");

    // Destroying the layer destroys its OS object; the survivor keeps presenting.
    layer_a->reset();
    fixture.roundtrip(window);
    expect(fake.layers().layer_count() == 1, "destroying a layer removes its subsurface");
    (*layer_b)->present();
    fixture.roundtrip(window);
    auto survivor = fake.layers().snapshot();
    expect(survivor.size() == 1 &&
               survivor[0].placement == fake_wayland::FakeLayerPlacement::AboveParent,
           "the surviving layer is re-anchored above the parent");
    expect(LayerId{}.valid() == false, "the invalid id is the documented zero");
}

} // namespace

int main() {
    const char* runtime = std::getenv("XDG_RUNTIME_DIR");
    char directory[] = "/tmp/tessera-wl-layers-XXXXXX";
    if (runtime == nullptr || runtime[0] == '\0' || access(runtime, W_OK) != 0) {
        if (mkdtemp(directory) == nullptr) {
            tessera::testing::out()
                << "window_wayland_layers_fake: skipped (no writable XDG_RUNTIME_DIR)\n";
            return 0;
        }
        setenv("XDG_RUNTIME_DIR", directory, 1);
    }

    Fixture fixture;
    fake_wayland::FakeCompositor fake(std::vector<std::uint32_t>{0}, -1, fixture.socket.c_str());
    if (!fake.ok()) {
        expect(false, "the fake compositor creates its socket");
        return 1;
    }
    setenv("WAYLAND_DISPLAY", fixture.socket.c_str(), 1);
    setenv("TESSERA_WINDOW_BACKEND", "wayland", 1);

    auto platform = tessera::hal::create_platform(tessera::hal::PlatformDesc{});
    if (platform == nullptr) {
        expect(false, "the Wayland platform is created");
        return 1;
    }
    tessera::hal::WindowDesc desc;
    desc.title = "Tessera Wayland layer fake";
    desc.width = 320;
    desc.height = 200;
    desc.visible = false;
    auto window = platform->create_window(desc);
    if (window == nullptr) {
        expect(false, "the Wayland window is created");
        return 1;
    }
    exercise(*platform, *window, fake, fixture);

    if (failures == 0) {
        tessera::testing::out() << "window_wayland_layers_fake: ok\n";
    }
    return failures == 0 ? 0 : 1;
}

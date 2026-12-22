// SPDX-License-Identifier: MIT
//
// The native custom-element base (spec section 5): one instance per JSX node, constructed by the
// compile-time registry (slice 6) and driven by `ElementHost`. The vtable is the CPU slice of the
// spec plus the shapes the later slices consume, frozen now so generated subclasses compile
// against a stable ABI: `on_render` joins only when the render context has a device to record into
// (appended at the end, never inserted). Lifecycle errors are returned as `Error`, never thrown -
// the host converts any throw at these boundaries into an `Error` and disables the element
// (section 12). `on_semantics` shares the manifest defaults (section 10).

#pragma once

#include "tessera/element/context.hpp"
#include "tessera/element/event.hpp"
#include "tessera/element/frame_info.hpp"
#include "tessera/element/property_bag.hpp"
#include "tessera/element/snapshot.hpp"
#include "tessera/rendering/rhi/geometry.hpp"
#include "tessera/ui/boundary/error.hpp"

#include <cstdint>
#include <expected>
#include <string_view>

namespace tessera::element {

class ElementHost;

// Accessibility refinement handed to `on_semantics` (spec section 10). Seeded from the manifest
// defaults (see `ElementHost::semantics`); the element may override any field, including clearing a
// seeded value back to empty (the a11y builder then derives that field from the node as usual).
// `value` is the valuetext-style text (spec section 10, slice 4 as built): the a11y tree fills it
// only where the node derives no value of its own. Actions/states are still not carried - they
// derive from the role and the node's focusable flag in the builder (spec section 10 deferral).
struct SemanticsBuilder {
    std::string role;
    std::string name;
    std::string value;
    std::string description;
};

// The scene-update payload (spec section 5.1): schema-validated props (defaults materialized),
// logical size and scale, visibility/focus, and the frame facts.
struct CustomElementUpdate {
    const PropertyBag* props = nullptr;
    rendering::rhi::Extent2D logical_size;
    float scale = 1.0f;
    bool visible = true;
    bool focused = false;
    FrameInfo frame;
};

class CustomElement {
public:
    CustomElement() = default;
    virtual ~CustomElement() = default;

    CustomElement(const CustomElement&) = delete;
    CustomElement& operator=(const CustomElement&) = delete;

    // Create/reuse resources; no drawing. May fail with an `Error`.
    [[nodiscard]] virtual std::expected<void, ui::boundary::Error>
    on_attach(CustomElementContext& context) = 0;

    // Props/state/layout changed; UI thread; no GPU map/read/block.
    [[nodiscard]] virtual std::expected<void, ui::boundary::Error>
    on_update(const CustomElementUpdate& update) = 0;

    // Pixel target changed (logical size x scale).
    [[nodiscard]] virtual std::expected<void, ui::boundary::Error>
    on_resize(rendering::rhi::Extent2D pixel_size) = 0;

    // Normalized input in element-local coordinates (slice 3 routes it). May emit custom
    // events/capture/focus through `dispatch`.
    virtual EventResult on_event(const ElementEvent& event, CustomEventDispatch& dispatch) = 0;

    // Release resources. Runs exactly once per attach (host-enforced); must not throw (the host
    // swallows a throw into an `Error` and detaches anyway).
    virtual void on_detach() = 0;

    // Accessibility (section 10): `builder` arrives seeded with the manifest defaults; the default
    // body fills any empty field from the manifest. May throw - the host turns a throw into a
    // disabled element and the `_EXCEPTION` code (`ElementHost::semantics`).
    virtual void on_semantics(SemanticsBuilder& builder);

    // Plain-data state for structural assertions (section 11.5). No GPU statistics in slice 1.
    virtual CustomElementSnapshot snapshot() const;

    // Debug/headless-only command hook (section 11.5); returns false for unknown commands. Compiled
    // out unless `TESSERA_ENABLE_ELEMENT_TEST_HOOKS` is on (dev/headless builds): a release build
    // has no virtual hook, and `ElementHost::test_command` answers
    // `TESSERA_ELEMENT_TEST_HOOKS_DISABLED` without calling into the element.
#if defined(TESSERA_ENABLE_ELEMENT_TEST_HOOKS) && TESSERA_ENABLE_ELEMENT_TEST_HOOKS
    virtual bool on_test_command(std::string_view name, const TestArgs& args);
#endif

    // Element-local picking refinement for 3D/sub-targets (section 8); 0 = the element itself.
    virtual std::uint32_t hit_test_part(float local_x, float local_y) const;

    // Render this element into the context's offscreen target (section 6, slice 5 as built):
    // appended LAST so the generated-registry ABI never shifts (slice-1 promise). The host
    // drives it from `ElementSceneHost::render_tick` (pre-paint, UI thread in this engine —
    // the "render thread" of spec §5.1 is the thread that records the offscreen pass here).
    // Record GPU commands only; no UI mutation: calling back into bridge/host mutation
    // (`update`, `resize`, `detach`) is refused with `TESSERA_ELEMENT_RENDER_REENTRANT`
    // and counted, without disabling the element. `request_render` on the context is the
    // idempotent exception (it only sets the entry's render-needed flag). A throw becomes
    // `TESSERA_ELEMENT_EXCEPTION` and disables the element, like every virtual boundary.
    [[nodiscard]] virtual std::expected<void, ui::boundary::Error>
    on_render(CustomElementRenderContext& context) = 0;

    // A recognized pinch or rotate over the element (section 8, issue #1861), delivered only when
    // the manifest `input` declares it. Appended after `on_render`; the default ignores it.
    // `dispatch` works like in `on_event`: `prevent_default` keeps an ancestor `Scroll` from
    // zooming, `stop_propagation` claims the gesture.
    virtual EventResult on_gesture(const ElementGestureEvent& event, CustomEventDispatch& dispatch);

protected:
    friend class ElementHost;

    // The mounted manifest, set by the host before `on_attach`. Valid for the attach lifetime.
    [[nodiscard]] const ElementManifest* manifest() const {
        return manifest_;
    }
    void set_manifest(const ElementManifest* manifest) {
        manifest_ = manifest;
    }

private:
    const ElementManifest* manifest_ = nullptr;
};

} // namespace tessera::element

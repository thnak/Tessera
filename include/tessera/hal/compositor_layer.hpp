// SPDX-License-Identifier: MIT

// The OS-compositor layer seam for special surfaces (ADR-146 section 4, landing 5, issue #1854).
//
// Ordinary UI always renders into one window target. Only a special surface (a video/external
// surface, a `NativeHost` child window, an underlay/overlay hook) may be promoted to a separate OS
// layer. The process platform owns the OS connection and the compositor object (ADR-142); the
// window owns each layer's lifetime and its surface association by asking the platform's
// `Compositor` for one and destroying it when the surface goes away.
//
// This header names no OS type: a layer's presentation target is an opaque `NativeWindowHandle`
// that the RHI's existing swapchain path consumes, exactly as it consumes a window's. A platform
// that cannot express an OS layer (X11, Web/Wasm) reports `Unsupported` and the special surface
// composites inside the UI target instead (the documented fallback). Wayland implements it today:
// `Platform::compositor()` binds the process-level `wl_compositor`/`wl_subcompositor` and each
// layer is a synchronized child `wl_surface`; DirectComposition is the next backing.

#pragma once

#include "tessera/hal/window_desc.hpp"

#include <cstdint>
#include <expected>
#include <memory>
#include <string_view>

namespace tessera::hal {

class Window;

// Opaque identity of one compositor layer. 0 is never a valid id.
struct LayerId {
    std::uint64_t value = 0;

    [[nodiscard]] bool valid() const noexcept {
        return value != 0;
    }

    friend bool operator==(LayerId, LayerId) = default;
};

inline constexpr LayerId kInvalidLayerId{};

// Physical pixels, like every other compositor-facing extent.
struct LayerExtent {
    std::uint32_t width = 0;
    std::uint32_t height = 0;

    [[nodiscard]] bool valid() const noexcept {
        return width != 0 && height != 0;
    }

    friend bool operator==(const LayerExtent&, const LayerExtent&) = default;
};

// How the layer's pixels carry alpha. `Opaque` ignores the alpha channel; `Premultiplied` and
// `Straight` differ only in whether the color channels were multiplied by alpha already.
enum class LayerAlphaMode : std::uint8_t { Opaque, Premultiplied, Straight };

[[nodiscard]] constexpr std::string_view to_string(LayerAlphaMode mode) noexcept {
    switch (mode) {
    case LayerAlphaMode::Opaque:
        return "opaque";
    case LayerAlphaMode::Premultiplied:
        return "premultiplied";
    case LayerAlphaMode::Straight:
        return "straight";
    }
    return "opaque";
}

// Who receives input over the layer's region.
//  - `PassThrough`: the UI target under the layer receives the pointer (a video overlay).
//  - `NativeChild`: the layer owns its input as a native child surface (a `NativeHost` view).
//  - `UiOwnedRegion`: the UI keeps the region's input even though the layer paints over it (a
//    decoration the engine hit-tests itself).
enum class LayerHitTestPolicy : std::uint8_t { PassThrough, NativeChild, UiOwnedRegion };

[[nodiscard]] constexpr std::string_view to_string(LayerHitTestPolicy policy) noexcept {
    switch (policy) {
    case LayerHitTestPolicy::PassThrough:
        return "pass-through";
    case LayerHitTestPolicy::NativeChild:
        return "native-child";
    case LayerHitTestPolicy::UiOwnedRegion:
        return "ui-owned-region";
    }
    return "pass-through";
}

// The layer's placement relative to the UI target, in physical pixels: a translation plus an
// independent 2D scale about the layer's top-left corner. Rotation is deliberately deferred until
// a backend can express it on every target platform; a backend that cannot apply a field reports
// it by leaving the layer at its untransformed placement, never by silently clipping it.
struct LayerTransform {
    float offset_x_px = 0.0f;
    float offset_y_px = 0.0f;
    float scale_x = 1.0f;
    float scale_y = 1.0f;

    friend bool operator==(const LayerTransform&, const LayerTransform&) = default;
};

// The UI target's plane. A layer's `z_order` is signed: negative paints below the UI target,
// zero shares its plane (ordered by creation sequence), positive paints above it. The window's
// deterministic order is `(z_order, creation_sequence)` ascending, so two layers at the same
// plane never reorder between frames.
inline constexpr std::int32_t kLayerZUiTarget = 0;

struct CompositorLayerDesc {
    LayerExtent extent{};
    LayerAlphaMode alpha = LayerAlphaMode::Opaque;
    std::int32_t z_order = kLayerZUiTarget;
    LayerHitTestPolicy hit_test = LayerHitTestPolicy::PassThrough;
    bool visible = true;
    // 0 is fully transparent, 1 fully opaque. A backend that cannot apply per-layer opacity leaves
    // the layer fully opaque rather than failing the frame.
    float opacity = 1.0f;
    LayerTransform transform{};
};

enum class CompositorError : std::uint8_t {
    // The platform has no OS-compositor layer protocol (X11, Web/Wasm) or the compositor object is
    // absent. The caller falls back to in-target composition.
    Unsupported,
    InvalidExtent,
    // The platform's bounded layer table is full.
    OutOfLayers,
};

[[nodiscard]] constexpr std::string_view to_string(CompositorError error) noexcept {
    switch (error) {
    case CompositorError::Unsupported:
        return "unsupported";
    case CompositorError::InvalidExtent:
        return "invalid-extent";
    case CompositorError::OutOfLayers:
        return "out-of-layers";
    }
    return "unsupported";
}

// One OS-compositor layer. Owned by the window that created it: destroying it destroys the OS
// object, so its destructor is the layer's whole teardown path. Every method is UI-thread only.
class CompositorLayer {
public:
    CompositorLayer() = default;
    virtual ~CompositorLayer() = default;

    CompositorLayer(const CompositorLayer&) = delete;
    CompositorLayer& operator=(const CompositorLayer&) = delete;

    [[nodiscard]] virtual LayerId id() const noexcept = 0;
    [[nodiscard]] virtual const CompositorLayerDesc& desc() const noexcept = 0;

    // The native handle the RHI builds this layer's presentation surface from, or an empty handle
    // while the layer needs recreation after a device loss. The layer keeps ownership of the
    // underlying OS object; the renderer only reads it.
    [[nodiscard]] virtual NativeWindowHandle present_handle() const noexcept = 0;

    // A rejected update leaves the previous value in place and returns false; opacity outside
    // [0, 1] is clamped rather than rejected.
    [[nodiscard]] virtual bool set_extent(LayerExtent extent) = 0;
    [[nodiscard]] virtual bool set_opacity(float opacity) = 0;
    [[nodiscard]] virtual bool set_transform(const LayerTransform& transform) = 0;
    virtual void set_visible(bool visible) = 0;
    virtual void set_z_order(std::int32_t z_order) = 0;
    virtual void set_hit_test_policy(LayerHitTestPolicy policy) = 0;

    // Puts the layer's current content on screen. A hidden layer presents nothing. On Wayland the
    // commit is synchronized with the parent surface; a backend without a layer present reports a
    // no-op rather than presenting the UI target twice.
    virtual void present() = 0;

    // The GPU device was lost: drop the presentation target so the next `present()` recreates it
    // from `desc()`. The window driver calls this before it rebuilds its own swapchain. Never
    // blocks and never waits device-wide.
    virtual void device_lost() noexcept = 0;
};

// The process platform's compositor object. `Platform::compositor()` returns it, or null when the
// platform has none.
class Compositor {
public:
    virtual ~Compositor() = default;

    Compositor(const Compositor&) = delete;
    Compositor& operator=(const Compositor&) = delete;

    Compositor() = default;

    // Creates a layer associated with `parent`'s native surface. The returned layer belongs to the
    // caller (the window) and dies with it. `parent` must outlive the returned layer.
    [[nodiscard]] virtual std::expected<std::unique_ptr<CompositorLayer>, CompositorError>
    create_layer(Window& parent, const CompositorLayerDesc& desc) = 0;
};

} // namespace tessera::hal

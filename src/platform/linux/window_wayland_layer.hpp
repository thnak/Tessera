// SPDX-License-Identifier: MIT

// One Wayland OS-compositor layer: a child `wl_surface` plus a `wl_subsurface` attached to the
// window's parent surface (ADR-146 section 7, landing 5 follow-up, issue #1854).
//
// The layer is the `hal::CompositorLayer` the window owns; the process-level `wl_compositor` and
// `wl_subcompositor` belong to `WaylandCompositor` (`window_wayland_compositor.cpp`). The child
// surface is the native handle the RHI builds the layer's swapchain from, exactly as the window's
// own surface is: this file creates the OS object, not the buffer. `present()` applies the
// synchronized commit: the child is committed (its pending buffer came from the RHI swapchain) and
// then the parent is committed, which is what makes a synchronized subsurface's state visible.
//
// The header names no generated protocol type; the optional `wp_viewporter` and
// `wp_alpha_modifier_v1` objects are opaque pointers filled in only where the build and the
// compositor advertise them.

#pragma once

#include "tessera/hal/compositor_layer.hpp"

#include <cstdint>

struct wl_display;
struct wl_compositor;
struct wl_subcompositor;
struct wl_surface;
struct wl_subsurface;
struct wp_viewporter;
struct wp_viewport;
struct wp_alpha_modifier_v1;
struct wp_alpha_modifier_surface_v1;

namespace tessera::hal::detail {

class WaylandCompositorLayer;

// The compositor side of a layer: the stack list and the deterministic reorder. The layer calls
// `layer_destroyed` from its destructor before it destroys its protocol objects, so the compositor
// never holds a dangling pointer.
class WaylandLayerHost {
public:
    virtual ~WaylandLayerHost() = default;
    virtual void layer_destroyed(WaylandCompositorLayer& layer) noexcept = 0;
    virtual void reorder_layers() noexcept = 0;
};

class WaylandCompositorLayer final : public CompositorLayer {
public:
    // The process-level objects the compositor bound. Null optional pointers mean the compositor
    // did not advertise that protocol; the layer then reports the field unsupported instead of
    // faking it.
    struct Capabilities {
        wl_compositor* compositor = nullptr;
        wl_subcompositor* subcompositor = nullptr;
        wp_viewporter* viewporter = nullptr;
        wp_alpha_modifier_v1* alpha_modifier = nullptr;
    };

    WaylandCompositorLayer(LayerId id, std::uint64_t sequence, wl_display* display,
                           wl_surface* parent, const Capabilities& capabilities,
                           WaylandLayerHost& host, const CompositorLayerDesc& desc);
    ~WaylandCompositorLayer() override;

    WaylandCompositorLayer(const WaylandCompositorLayer&) = delete;
    WaylandCompositorLayer& operator=(const WaylandCompositorLayer&) = delete;

    [[nodiscard]] bool valid() const noexcept {
        return surface_ != nullptr && subsurface_ != nullptr;
    }

    [[nodiscard]] LayerId id() const noexcept override {
        return id_;
    }
    [[nodiscard]] const CompositorLayerDesc& desc() const noexcept override {
        return desc_;
    }
    [[nodiscard]] NativeWindowHandle present_handle() const noexcept override;
    [[nodiscard]] std::uint64_t sequence() const noexcept {
        return sequence_;
    }

    [[nodiscard]] bool set_extent(LayerExtent extent) override;
    [[nodiscard]] bool set_opacity(float opacity) override;
    [[nodiscard]] bool set_transform(const LayerTransform& transform) override;
    void set_visible(bool visible) override;
    void set_z_order(std::int32_t z_order) override;
    void set_hit_test_policy(LayerHitTestPolicy policy) override;
    void present() override;
    void device_lost() noexcept override;

    // Called by the compositor while it builds the stack order. The requests are double-buffered
    // and take effect on this layer's next parent commit.
    void place_below_parent() noexcept;
    void place_above_parent() noexcept;
    void place_above(WaylandCompositorLayer& previous) noexcept;

private:
    void apply_position() noexcept;
    void apply_input_region() noexcept;
    void apply_opaque_region() noexcept;
    void apply_destination() noexcept;
    void apply_alpha_multiplier() noexcept;
    void commit_parent() noexcept;

    LayerId id_{};
    std::uint64_t sequence_ = 0;
    wl_display* display_ = nullptr;
    wl_compositor* compositor_ = nullptr;
    wl_surface* parent_ = nullptr;
    wl_surface* surface_ = nullptr;
    wl_subsurface* subsurface_ = nullptr;
    wp_viewport* viewport_ = nullptr;
    wp_alpha_modifier_surface_v1* alpha_surface_ = nullptr;
    WaylandLayerHost& host_;
    CompositorLayerDesc desc_{};
    bool reported_opacity_ = false;
    bool reported_scale_ = false;
};

} // namespace tessera::hal::detail

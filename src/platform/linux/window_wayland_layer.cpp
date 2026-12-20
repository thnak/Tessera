// SPDX-License-Identifier: MIT

// The Wayland child-surface/subsurface of one OS-compositor layer (ADR-146 section 7, landing 5
// follow-up, issue #1854). See `window_wayland_layer.hpp` for the contract and
// `window_wayland_layer_plan.hpp` for the protocol-independent arithmetic.

#include "window_wayland_layer.hpp"
#include "window_wayland_layer_plan.hpp"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <wayland-client.h>

#if defined(TESSERA_HAS_WAYLAND_VIEWPORTER)
#include "viewporter-client-protocol.h"
#endif
#if defined(TESSERA_HAS_WAYLAND_ALPHA_MODIFIER)
#include "alpha-modifier-v1-client-protocol.h"
#endif

namespace tessera::hal::detail {
namespace {

void report_unsupported(const char* reason) noexcept {
    std::fprintf(stderr, "TESSERA_COMPOSITOR_LAYER_WAYLAND_UNSUPPORTED: %s\n", reason);
}

// A child surface receives `enter`/`leave` once the compositor maps it. libwayland refuses to
// dispatch an event whose listener is null, so every surface this backend creates installs one even
// though a layer never needs the output identity (the window's own surface owns occlusion).
void on_surface_enter(void*, wl_surface*, wl_output*) {}
void on_surface_leave(void*, wl_surface*, wl_output*) {}
// The two preferred-buffer events arrived with wl_surface version 6; an older libwayland's listener
// struct has only the first two entries.
#if defined(WL_SURFACE_PREFERRED_BUFFER_SCALE_SINCE_VERSION)
void on_preferred_scale(void*, wl_surface*, std::int32_t) {}
void on_preferred_transform(void*, wl_surface*, std::uint32_t) {}

const wl_surface_listener kSurfaceListener = {on_surface_enter, on_surface_leave,
                                              on_preferred_scale, on_preferred_transform};
#else
const wl_surface_listener kSurfaceListener = {on_surface_enter, on_surface_leave};
#endif

// Protocol coordinates and extents are int32; the seam's are uint32. A pathological extent clamps
// instead of wrapping negative.
std::int32_t to_protocol(std::uint32_t value) noexcept {
    return value > static_cast<std::uint32_t>(std::numeric_limits<std::int32_t>::max())
               ? std::numeric_limits<std::int32_t>::max()
               : static_cast<std::int32_t>(value);
}

} // namespace

WaylandCompositorLayer::WaylandCompositorLayer(LayerId id, std::uint64_t sequence,
                                               wl_display* display, wl_surface* parent,
                                               const Capabilities& capabilities,
                                               WaylandLayerHost& host,
                                               const CompositorLayerDesc& desc)
    : id_(id),
      sequence_(sequence),
      display_(display),
      compositor_(capabilities.compositor),
      parent_(parent),
      host_(host),
      desc_(desc) {
    if (display_ == nullptr || compositor_ == nullptr || parent_ == nullptr ||
        capabilities.subcompositor == nullptr) {
        return;
    }
    surface_ = wl_compositor_create_surface(compositor_);
    if (surface_ == nullptr) {
        return;
    }
    // No-op listener: see kSurfaceListener above (enter/leave once the child maps).
    wl_surface_add_listener(surface_, &kSurfaceListener, nullptr);
    subsurface_ = wl_subcompositor_get_subsurface(capabilities.subcompositor, surface_, parent_);
    if (subsurface_ == nullptr) {
        return;
    }
    // Synchronized mode is the documented rule: the child's state (its swapchain buffer, position,
    // input region, opaque region, scale) becomes visible on the parent's commit, so a layer
    // present can never race the UI target's present.
    wl_subsurface_set_sync(subsurface_);
#if defined(TESSERA_HAS_WAYLAND_VIEWPORTER)
    if (capabilities.viewporter != nullptr) {
        viewport_ = wp_viewporter_get_viewport(capabilities.viewporter, surface_);
    }
#endif
#if defined(TESSERA_HAS_WAYLAND_ALPHA_MODIFIER)
    if (capabilities.alpha_modifier != nullptr) {
        alpha_surface_ = wp_alpha_modifier_v1_get_surface(capabilities.alpha_modifier, surface_);
    }
#endif
    apply_position();
    apply_input_region();
    apply_opaque_region();
    apply_destination();
    apply_alpha_multiplier();
}

WaylandCompositorLayer::~WaylandCompositorLayer() {
    // The compositor's stack list must forget this layer before its protocol objects go away, but
    // the reorder that follows a removal is deferred to the next present (this object is still
    // being torn down).
    host_.layer_destroyed(*this);
#if defined(TESSERA_HAS_WAYLAND_ALPHA_MODIFIER)
    if (alpha_surface_ != nullptr) {
        wp_alpha_modifier_surface_v1_destroy(alpha_surface_);
        alpha_surface_ = nullptr;
    }
#endif
#if defined(TESSERA_HAS_WAYLAND_VIEWPORTER)
    if (viewport_ != nullptr) {
        wp_viewport_destroy(viewport_);
        viewport_ = nullptr;
    }
#endif
    if (subsurface_ != nullptr) {
        wl_subsurface_destroy(subsurface_);
        subsurface_ = nullptr;
    }
    if (surface_ != nullptr) {
        wl_surface_destroy(surface_);
        surface_ = nullptr;
    }
}

NativeWindowHandle WaylandCompositorLayer::present_handle() const noexcept {
    return NativeWindowHandle{display_, surface_};
}

bool WaylandCompositorLayer::set_extent(LayerExtent extent) {
    if (!extent.valid()) {
        return false;
    }
    desc_.extent = extent;
    apply_input_region();
    apply_opaque_region();
    apply_destination();
    return true;
}

bool WaylandCompositorLayer::set_opacity(float opacity) {
    if (!std::isfinite(opacity)) {
        return false;
    }
    desc_.opacity = opacity < 0.0f ? 0.0f : (opacity > 1.0f ? 1.0f : opacity);
    apply_alpha_multiplier();
    return true;
}

bool WaylandCompositorLayer::set_transform(const LayerTransform& transform) {
    if (!std::isfinite(transform.offset_x_px) || !std::isfinite(transform.offset_y_px) ||
        !std::isfinite(transform.scale_x) || !std::isfinite(transform.scale_y)) {
        return false;
    }
    desc_.transform = transform;
    apply_position();
    apply_destination();
    return true;
}

void WaylandCompositorLayer::set_visible(bool visible) {
    if (desc_.visible == visible) {
        return;
    }
    desc_.visible = visible;
    if (!visible) {
        // A null-buffer attach removes the presented content: the documented Wayland "hidden
        // surface" state. The parent commit applies it because the child is synchronized.
        wl_surface_attach(surface_, nullptr, 0, 0);
        wl_surface_commit(surface_);
        commit_parent();
    }
}

void WaylandCompositorLayer::set_z_order(std::int32_t z_order) {
    desc_.z_order = z_order;
    // The compositor re-derives the stack order at the next present; reordering here would have to
    // know every sibling.
}

void WaylandCompositorLayer::set_hit_test_policy(LayerHitTestPolicy policy) {
    desc_.hit_test = policy;
    apply_input_region();
}

void WaylandCompositorLayer::present() {
    if (!desc_.visible || surface_ == nullptr) {
        return;
    }
    host_.reorder_layers();
    // The RHI's swapchain for this layer attaches and commits its buffer; committing the child
    // again is a no-op without a pending buffer. The parent commit is what applies the
    // synchronized state, including a buffer the swapchain just attached.
    wl_surface_commit(surface_);
    commit_parent();
}

void WaylandCompositorLayer::device_lost() noexcept {
    // Wayland presentation has no device object of its own: the renderer's swapchain owns the GPU
    // device, and the child surface survives a device loss. The documented no-op path.
}

void WaylandCompositorLayer::place_below_parent() noexcept {
    if (subsurface_ != nullptr && parent_ != nullptr) {
        wl_subsurface_place_below(subsurface_, parent_);
    }
}

void WaylandCompositorLayer::place_above_parent() noexcept {
    if (subsurface_ != nullptr && parent_ != nullptr) {
        wl_subsurface_place_above(subsurface_, parent_);
    }
}

void WaylandCompositorLayer::place_above(WaylandCompositorLayer& previous) noexcept {
    if (subsurface_ != nullptr && previous.surface_ != nullptr) {
        wl_subsurface_place_above(subsurface_, previous.surface_);
    }
}

void WaylandCompositorLayer::apply_position() noexcept {
    if (subsurface_ == nullptr) {
        return;
    }
    const WaylandLayerPosition position = layer_position(desc_.transform);
    wl_subsurface_set_position(subsurface_, position.x, position.y);
}

void WaylandCompositorLayer::apply_input_region() noexcept {
    if (surface_ == nullptr || compositor_ == nullptr) {
        return;
    }
    if (layer_input_region(desc_.hit_test) == WaylandInputRegion::Full) {
        // A null input region means the whole surface receives input.
        wl_surface_set_input_region(surface_, nullptr);
        return;
    }
    wl_region* region = wl_compositor_create_region(compositor_);
    if (region == nullptr) {
        return;
    }
    // An empty region routes every pointer event through to the UI target underneath.
    wl_surface_set_input_region(surface_, region);
    wl_region_destroy(region);
}

void WaylandCompositorLayer::apply_opaque_region() noexcept {
    if (surface_ == nullptr || compositor_ == nullptr) {
        return;
    }
    if (desc_.alpha != LayerAlphaMode::Opaque) {
        wl_surface_set_opaque_region(surface_, nullptr);
        return;
    }
    wl_region* region = wl_compositor_create_region(compositor_);
    if (region == nullptr) {
        return;
    }
    if (desc_.extent.valid()) {
        wl_region_add(region, 0, 0, to_protocol(desc_.extent.width),
                      to_protocol(desc_.extent.height));
    }
    wl_surface_set_opaque_region(surface_, region);
    wl_region_destroy(region);
}

void WaylandCompositorLayer::apply_destination() noexcept {
    const bool scaled = needs_scale(desc_.transform);
    if (scaled && !scale_is_expressible(desc_.transform)) {
        // Never clip: a non-positive scale is not a viewporter destination, so the layer keeps its
        // untransformed placement (and the previous destination is reset if it had one).
        if (!reported_scale_) {
            reported_scale_ = true;
            report_unsupported("a non-positive layer scale cannot be expressed; the layer keeps "
                               "its 1:1 placement");
        }
#if defined(TESSERA_HAS_WAYLAND_VIEWPORTER)
        if (viewport_ != nullptr && desc_.extent.valid()) {
            wp_viewport_set_destination(viewport_, to_protocol(desc_.extent.width),
                                        to_protocol(desc_.extent.height));
        }
#endif
        return;
    }
#if defined(TESSERA_HAS_WAYLAND_VIEWPORTER)
    if (viewport_ == nullptr) {
        return;
    }
    if (!desc_.extent.valid()) {
        // -1 resets the viewport to the buffer's own size.
        wp_viewport_set_destination(viewport_, -1, -1);
        return;
    }
    if (!scaled) {
        wp_viewport_set_destination(viewport_, to_protocol(desc_.extent.width),
                                    to_protocol(desc_.extent.height));
        return;
    }
    const LayerExtent destination = layer_destination(desc_.extent, desc_.transform);
    wp_viewport_set_destination(viewport_, to_protocol(destination.width),
                                to_protocol(destination.height));
#else
    if (scaled && !reported_scale_) {
        reported_scale_ = true;
        report_unsupported("layer scale needs wp_viewporter (not advertised); the layer keeps its "
                           "1:1 placement");
    }
#endif
}

void WaylandCompositorLayer::apply_alpha_multiplier() noexcept {
#if defined(TESSERA_HAS_WAYLAND_ALPHA_MODIFIER)
    if (alpha_surface_ == nullptr) {
        if (desc_.opacity < 1.0f && !reported_opacity_) {
            reported_opacity_ = true;
            report_unsupported("per-layer opacity needs wp_alpha_modifier_v1 (not advertised); the "
                               "layer stays fully opaque");
        }
        return;
    }
    wp_alpha_modifier_surface_v1_set_multiplier(alpha_surface_, alpha_multiplier(desc_.opacity));
#else
    if (desc_.opacity < 1.0f && !reported_opacity_) {
        reported_opacity_ = true;
        report_unsupported("per-layer opacity needs wp_alpha_modifier_v1 (not built); the layer "
                           "stays fully opaque");
    }
#endif
}

void WaylandCompositorLayer::commit_parent() noexcept {
    if (parent_ != nullptr) {
        wl_surface_commit(parent_);
    }
}

} // namespace tessera::hal::detail

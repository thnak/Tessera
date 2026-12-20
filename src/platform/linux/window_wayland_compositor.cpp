// SPDX-License-Identifier: MIT

// The Wayland implementation of the OS-compositor layer seam (ADR-146 section 7, landing 5
// follow-up, issue #1854). See `window_wayland_compositor.hpp`.

#include "tessera/hal/timer/steady_time.hpp"
#include "tessera/hal/window.hpp"
#include "window_wayland_compositor.hpp"
#include "window_wayland_dispatch.hpp"
#include "window_wayland_layer.hpp"
#include "window_wayland_layer_plan.hpp"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string_view>
#include <vector>
#include <wayland-client.h>

#if defined(TESSERA_HAS_WAYLAND_VIEWPORTER)
#include "viewporter-client-protocol.h"
#endif
#if defined(TESSERA_HAS_WAYLAND_ALPHA_MODIFIER)
#include "alpha-modifier-v1-client-protocol.h"
#endif

namespace tessera::hal::detail {
namespace {

// Wayland 4 adds damage_buffer, which this backend does not need; asking for a newer version than
// the compositor advertises is a protocol error.
constexpr std::uint32_t kCompositorVersion = 4;
// Binding the process-level globals is bounded like the window's xdg-shell bring-up: a session that
// never answers must not park the UI thread (ADR-021). This only runs when the app asks for a layer
// before the platform's shared connection was dispatched.
constexpr double kGlobalsTimeoutSeconds = 2.0;

void report_unsupported(const char* reason) noexcept {
    std::fprintf(stderr, "TESSERA_COMPOSITOR_LAYER_WAYLAND_UNSUPPORTED: %s\n", reason);
}

} // namespace

class WaylandCompositor final : public Compositor, public WaylandLayerHost {
public:
    explicit WaylandCompositor(WaylandConnection& connection);
    ~WaylandCompositor() override;

    WaylandCompositor(const WaylandCompositor&) = delete;
    WaylandCompositor& operator=(const WaylandCompositor&) = delete;

    [[nodiscard]] std::expected<std::unique_ptr<CompositorLayer>, CompositorError>
    create_layer(Window& parent, const CompositorLayerDesc& desc) override;
    void layer_destroyed(WaylandCompositorLayer& layer) noexcept override;
    void reorder_layers() noexcept override;

    void on_global(wl_registry* registry, std::uint32_t name, const char* interface,
                   std::uint32_t version);
    [[nodiscard]] WaylandCompositorCapabilities capabilities() const noexcept {
        return WaylandCompositorCapabilities{subcompositor_ != nullptr, viewporter_ != nullptr,
                                             alpha_modifier_ != nullptr};
    }

    // The wl_registry listeners the constructor installs (the generated C listener struct cannot
    // name private members).
    static void registry_global(void* data, wl_registry* registry, std::uint32_t name,
                                const char* interface, std::uint32_t version) {
        static_cast<WaylandCompositor*>(data)->on_global(registry, name, interface, version);
    }
    static void registry_global_remove(void*, wl_registry*, std::uint32_t) {
        // wl_compositor/wl_subcompositor are not removable globals; a removed viewporter or alpha
        // modifier keeps the object bound (the protocol has no "global gone" request).
    }
    // `wl_display.sync` marks the point after which the registry's initial enumeration has been
    // processed. Waiting for it (instead of only a deadline) means a compositor without
    // wl_subcompositor answers "unsupported" after one round trip, not after the timeout.
    static void sync_done(void* data, wl_callback* callback, std::uint32_t) {
        auto* self = static_cast<WaylandCompositor*>(data);
        self->enumeration_pending_ = false;
        self->enumeration_done_ = true;
        self->sync_callback_ = nullptr;
        wl_callback_destroy(callback);
    }

private:
    [[nodiscard]] bool globals_ready() const noexcept {
        return compositor_ != nullptr && subcompositor_ != nullptr;
    }
    void wait_for_globals();
    [[nodiscard]] WaylandCompositorLayer::Capabilities layer_capabilities() const noexcept {
        return WaylandCompositorLayer::Capabilities{compositor_, subcompositor_, viewporter_,
                                                    alpha_modifier_};
    }

    WaylandConnection* connection_ = nullptr;
    wl_display* display_ = nullptr;
    wl_registry* registry_ = nullptr;
    wl_compositor* compositor_ = nullptr;
    wl_subcompositor* subcompositor_ = nullptr;
    wp_viewporter* viewporter_ = nullptr;
    wp_alpha_modifier_v1* alpha_modifier_ = nullptr;
    std::vector<WaylandCompositorLayer*> layers_;
    std::vector<WaylandCompositorLayer*> order_;
    std::vector<LayerId> placed_;
    std::uint64_t next_id_ = 1;
    std::uint64_t next_sequence_ = 1;
    wl_callback* sync_callback_ = nullptr;
    bool enumeration_pending_ = false;
    bool enumeration_done_ = false;
    bool reported_missing_subcompositor_ = false;
    bool reported_straight_alpha_ = false;
};

namespace {

const wl_registry_listener kRegistryListener = {WaylandCompositor::registry_global,
                                                WaylandCompositor::registry_global_remove};

const wl_callback_listener kSyncListener = {WaylandCompositor::sync_done};

} // namespace

WaylandCompositor::WaylandCompositor(WaylandConnection& connection)
    : connection_(&connection),
      display_(connection.display()) {
    if (display_ == nullptr) {
        return;
    }
    registry_ = wl_display_get_registry(display_);
    if (registry_ != nullptr) {
        wl_registry_add_listener(registry_, &kRegistryListener, this);
    }
}

WaylandCompositor::~WaylandCompositor() {
    if (sync_callback_ != nullptr) {
        wl_callback_destroy(sync_callback_);
        sync_callback_ = nullptr;
    }
#if defined(TESSERA_HAS_WAYLAND_ALPHA_MODIFIER)
    if (alpha_modifier_ != nullptr) {
        wp_alpha_modifier_v1_destroy(alpha_modifier_);
        alpha_modifier_ = nullptr;
    }
#endif
#if defined(TESSERA_HAS_WAYLAND_VIEWPORTER)
    if (viewporter_ != nullptr) {
        wp_viewporter_destroy(viewporter_);
        viewporter_ = nullptr;
    }
#endif
    if (subcompositor_ != nullptr) {
        wl_subcompositor_destroy(subcompositor_);
        subcompositor_ = nullptr;
    }
    if (compositor_ != nullptr) {
        wl_compositor_destroy(compositor_);
        compositor_ = nullptr;
    }
    if (registry_ != nullptr) {
        wl_registry_destroy(registry_);
        registry_ = nullptr;
    }
}

void WaylandCompositor::on_global(wl_registry* registry, std::uint32_t name, const char* interface,
                                  std::uint32_t version) {
    if (interface == nullptr) {
        return;
    }
    const std::string_view name_view(interface);
    if (name_view == wl_compositor_interface.name && compositor_ == nullptr) {
        compositor_ = static_cast<wl_compositor*>(wl_registry_bind(
            registry, name, &wl_compositor_interface, std::min(version, kCompositorVersion)));
        return;
    }
    if (name_view == wl_subcompositor_interface.name && subcompositor_ == nullptr) {
        subcompositor_ = static_cast<wl_subcompositor*>(
            wl_registry_bind(registry, name, &wl_subcompositor_interface, 1));
        return;
    }
#if defined(TESSERA_HAS_WAYLAND_VIEWPORTER)
    if (name_view == wp_viewporter_interface.name && viewporter_ == nullptr) {
        viewporter_ = static_cast<wp_viewporter*>(
            wl_registry_bind(registry, name, &wp_viewporter_interface, 1));
        return;
    }
#endif
#if defined(TESSERA_HAS_WAYLAND_ALPHA_MODIFIER)
    if (name_view == wp_alpha_modifier_v1_interface.name && alpha_modifier_ == nullptr) {
        alpha_modifier_ = static_cast<wp_alpha_modifier_v1*>(
            wl_registry_bind(registry, name, &wp_alpha_modifier_v1_interface, 1));
        return;
    }
#endif
}

void WaylandCompositor::wait_for_globals() {
    if (globals_ready() || connection_ == nullptr || display_ == nullptr) {
        return;
    }
    if (enumeration_done_) {
        // The initial enumeration completed and a required global is absent: report unsupported
        // now, never wait out the deadline.
        return;
    }
    if (!enumeration_pending_) {
        sync_callback_ = wl_display_sync(display_);
        if (sync_callback_ == nullptr) {
            return;
        }
        enumeration_pending_ = true;
        wl_callback_add_listener(sync_callback_, &kSyncListener, this);
    }
    const double deadline = steady_now_seconds() + kGlobalsTimeoutSeconds;
    while (enumeration_pending_ && steady_now_seconds() < deadline) {
        if (!connection_->wait_once(deadline)) {
            return;
        }
    }
}

std::expected<std::unique_ptr<CompositorLayer>, CompositorError>
WaylandCompositor::create_layer(Window& parent, const CompositorLayerDesc& desc) {
    if (display_ == nullptr || connection_ == nullptr || connection_->lost()) {
        return std::unexpected(CompositorError::Unsupported);
    }
    if (!desc.extent.valid()) {
        return std::unexpected(CompositorError::InvalidExtent);
    }
    if (!supports_alpha_mode(desc.alpha)) {
        if (!reported_straight_alpha_) {
            reported_straight_alpha_ = true;
            report_unsupported("straight-alpha layers need a buffer conversion the compositor does "
                               "not provide; the special surface stays in the UI target");
        }
        return std::unexpected(CompositorError::Unsupported);
    }
    wait_for_globals();
    if (!globals_ready()) {
        if (!reported_missing_subcompositor_) {
            reported_missing_subcompositor_ = true;
            report_unsupported("the compositor has no wl_subcompositor global; the special surface "
                               "stays in the UI target");
        }
        return std::unexpected(CompositorError::Unsupported);
    }
    const NativeWindowHandle native = parent.native_handle();
    if (native.display == nullptr || native.window == nullptr ||
        native.display != static_cast<void*>(display_)) {
        return std::unexpected(CompositorError::Unsupported);
    }
    auto layer = std::make_unique<WaylandCompositorLayer>(
        LayerId{next_id_}, next_sequence_, display_, static_cast<wl_surface*>(native.window),
        layer_capabilities(), *this, desc);
    if (!layer->valid()) {
        return std::unexpected(CompositorError::Unsupported);
    }
    ++next_id_;
    ++next_sequence_;
    layers_.push_back(layer.get());
    // Grow the ordering scratch at creation, never on the present path.
    order_.reserve(layers_.size());
    placed_.reserve(layers_.size());
    placed_.clear(); // a new sibling invalidates the stack order
    return layer;
}

void WaylandCompositor::layer_destroyed(WaylandCompositorLayer& layer) noexcept {
    const auto it = std::find(layers_.begin(), layers_.end(), &layer);
    if (it != layers_.end()) {
        layers_.erase(it);
    }
    placed_.clear(); // re-derive on the next present, after this object is gone
}

void WaylandCompositor::reorder_layers() noexcept {
    if (layers_.empty()) {
        return;
    }
    order_.assign(layers_.begin(), layers_.end());
    std::sort(order_.begin(), order_.end(),
              [](const WaylandCompositorLayer* first, const WaylandCompositorLayer* second) {
                  if (first->desc().z_order != second->desc().z_order) {
                      return first->desc().z_order < second->desc().z_order;
                  }
                  return first->sequence() < second->sequence();
              });
    bool unchanged = placed_.size() == order_.size();
    for (std::size_t index = 0; unchanged && index < order_.size(); ++index) {
        unchanged = placed_[index] == order_[index]->id();
    }
    if (unchanged) {
        return;
    }
    for (std::size_t index = 0; index < order_.size(); ++index) {
        WaylandCompositorLayer& layer = *order_[index];
        const bool has_previous = index > 0;
        const std::int32_t previous_z =
            has_previous ? order_[index - 1]->desc().z_order : kLayerZUiTarget;
        switch (stack_placement(layer.desc().z_order, has_previous, previous_z)) {
        case WaylandStackPlacement::BelowParent:
            layer.place_below_parent();
            break;
        case WaylandStackPlacement::AboveParent:
            layer.place_above_parent();
            break;
        case WaylandStackPlacement::AbovePrevious:
            layer.place_above(*order_[index - 1]);
            break;
        }
    }
    placed_.clear();
    placed_.reserve(order_.size());
    for (const WaylandCompositorLayer* layer : order_) {
        placed_.push_back(layer->id());
    }
}

std::unique_ptr<Compositor> create_wayland_compositor(WaylandConnection& connection) {
    if (connection.display() == nullptr) {
        return nullptr;
    }
    return std::make_unique<WaylandCompositor>(connection);
}

WaylandCompositorCapabilities
wayland_compositor_capabilities(const Compositor& compositor) noexcept {
    return static_cast<const WaylandCompositor&>(compositor).capabilities();
}

} // namespace tessera::hal::detail

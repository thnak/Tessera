// SPDX-License-Identifier: MIT
//
// AppHost overlay entry points: input routing for transient overlays and open/close. Split out of
// host.cpp, which was over its size budget.

#include "host_impl.hpp"
#include "tessera/app/host.hpp"
#include "tessera/ui/key_code.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"

#include <utility>

namespace tessera::app {

bool AppHost::handle_overlay_input(const ui::InputEvent& event) {
    Impl& state = *impl_;
    if (event.type == ui::InputEventType::BackRequested) {
        return state.handle_back_request();
    }
    if (!state.overlay_host) {
        return false;
    }
    ui::OverlayHost& overlays = *state.overlay_host;
    switch (event.type) {
    case ui::InputEventType::KeyDown:
        if (event.key == ui::key::kEscape && overlays.handle_escape()) {
            state.escape_swallowed = true;
            state.loop.mark_render_dirty();
            return true;
        }
        return false;
    case ui::InputEventType::KeyUp:
        // The release that belongs to a consumed press must not reach a focused control alone.
        if (event.key == ui::key::kEscape && state.escape_swallowed) {
            state.escape_swallowed = false;
            return true;
        }
        return false;
    case ui::InputEventType::PointerDown:
        // The press still reaches whatever is under it; only the overlays close.
        if (overlays.handle_pointer_down(event.x, event.y) > 0) {
            state.loop.mark_render_dirty();
        }
        return false;
    case ui::InputEventType::Blur:
        if (overlays.close_transient() > 0) {
            state.loop.mark_render_dirty();
        }
        return false;
    default:
        return false;
    }
}

ui::OverlayHost& AppHost::overlays() {
    if (!impl_->overlay_host) {
        impl_->overlay_host = std::make_unique<ui::OverlayHost>(impl_->root);
        impl_->overlay_host->set_focus_manager(impl_->focus_manager);
    }
    return *impl_->overlay_host;
}

void AppHost::attach_focus_manager(ui::FocusManager& focus) {
    impl_->focus_manager = &focus;
    if (impl_->overlay_host) {
        impl_->overlay_host->set_focus_manager(&focus);
    }
}

void AppHost::attach_input_router(ui::InputRouter& router) {
    attach_focus_manager(router.focus_manager());
    router.set_wheel_smoothing(true);
    // Static-text selection (issue #1326 slice 2): this host is the established owner of the
    // router's collaborators (wheel smoothing and the focus manager above, the behavior services
    // through `set_host_services`), so it lends the selection bridge the same way - built from
    // this host's styles and one native clipboard, owned by `impl_` and cleared in the
    // destructor before either dies. The paint metrics reach the bridge through the
    // `selection_metrics` slot (slice T4): a driver with a real face (the window driver) lends
    // its text stack's source through `set_selection_metrics`, and the bridge re-reads the slot
    // per hit, so caret geometry follows the painted face; a host that lends nothing (headless,
    // tests) keeps the deterministic stub, byte-identical to the pre-T4 behaviour.
    if (!impl_->selection_clipboard) {
        impl_->selection_clipboard = hal::create_native_clipboard();
    }
    // The bridge takes the address of the provider_view slot, not the provider object:
    // rebuild_style_tree replaces the object (and republishes the slot), and a captured raw
    // pointer would dangle on the first press after a rebuild. The metrics slot is the same
    // shape for the same reason: the lender replaces its text stack across device generations.
    impl_->selection_bridge = ui::make_static_selection_bridge(
        &impl_->provider_view, &impl_->selection_metrics, impl_->selection_clipboard.get());
    router.set_static_selection_bridge(impl_->selection_bridge);
}

void AppHost::set_selection_metrics(const ui::paint::PaintTextMetricsSource* metrics) {
    // One write to the host-owned slot the bridge re-reads per hit: lending, clearing and
    // re-lending across a text-stack generation need no bridge rebuild and leave every other
    // collaborator untouched. The borrow contract (clear before the lender dies) is the
    // setter's documented half; the window driver is the shipped lender.
    impl_->selection_metrics = metrics;
}

ui::OverlayHandle AppHost::open_overlay(ui::OverlaySpec spec) {
    const ui::OverlayHandle handle = overlays().open(std::move(spec));
    impl_->loop.mark_render_dirty();
    return handle;
}

bool AppHost::close_overlay(ui::OverlayHandle handle) {
    const bool closed = overlays().close(handle);
    if (closed) {
        impl_->loop.mark_render_dirty();
    }
    return closed;
}

} // namespace tessera::app

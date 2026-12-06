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

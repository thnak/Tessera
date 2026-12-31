// SPDX-License-Identifier: MIT
//
// The host's Back dispatch (docs/specs/studio-device-profiles-v1.md section 4, issue #445): a
// BackRequested input resolves against the topmost dismissible overlay, then the app's route-level
// handler, and is otherwise reported as unhandled for the embedding host to act on.

#include "host_impl.hpp"
#include "tessera/app/host.hpp"
#include "tessera/ui/scene/update_scheduler.hpp"

namespace tessera::app {

void AppHost::set_back_handler(BackHandler handler, void* user) {
    impl_->back_handler = handler;
    impl_->back_handler_user = user;
}

void AppHost::set_forward_handler(BackHandler handler, void* user) {
    impl_->forward_handler = handler;
    impl_->forward_handler_user = user;
}

bool AppHost::navigate_history(bool forward) {
    Impl& state = *impl_;
    if (!forward) {
        (void)state.handle_back_request();
        return state.last_back != BackDispatch::Unhandled;
    }
    const ui::RouteDriver driver =
        state.scheduler != nullptr ? state.scheduler->route_driver() : ui::RouteDriver{};
    const bool moved =
        (state.forward_handler != nullptr && state.forward_handler(state.forward_handler_user)) ||
        (driver.forward != nullptr && driver.forward(driver.user));
    if (moved) {
        state.loop.mark_render_dirty();
    }
    return moved;
}

BackDispatch AppHost::last_back_dispatch() const {
    return impl_->last_back;
}

std::size_t AppHost::unhandled_back_count() const {
    return impl_->unhandled_backs;
}

void AppHost::Impl::enter_frame_boundary() {
    if (overlay_host) {
        overlay_host->flush();
    }
    if (scheduler != nullptr && scheduler->route_driver().frame_boundary != nullptr) {
        scheduler->route_driver().frame_boundary(scheduler->route_driver().user);
    }
}

bool AppHost::Impl::handle_back_request() {
    // Overlay first, then the route stack, then report: the order of navigation-v1.md section
    // 10.1. The request is always consumed here; the scene has no Back event.
    const ui::RouteDriver driver =
        scheduler != nullptr ? scheduler->route_driver() : ui::RouteDriver{};
    if (overlay_host && overlay_host->handle_back()) {
        last_back = BackDispatch::OverlayDismissed;
        loop.mark_render_dirty();
    } else if ((back_handler != nullptr && back_handler(back_handler_user)) ||
               (driver.back != nullptr && driver.back(driver.user))) {
        last_back = BackDispatch::HandlerConsumed;
        loop.mark_render_dirty();
    } else {
        last_back = BackDispatch::Unhandled;
        ++unhandled_backs;
    }
    return true;
}

} // namespace tessera::app

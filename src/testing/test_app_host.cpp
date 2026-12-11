// SPDX-License-Identifier: MIT
//
// What `TestApp` shares with a window host (#1527, docs/specs/dom-substitutes-v1.md section 9): the
// services a behavior reads and the window notices. Its own file keeps test_app.cpp inside its size
// budget.

#include "tessera/testing/test_app.hpp"

#include <cstdlib>

namespace tessera::testing {

// The layout read model, a window title and a clipboard, handed to every behavior through the
// router at attach time; a behavior that reads the layout re-reads it right after each frame's
// layout, as in a window.
void TestApp::install_host_services() {
    host_services_.layout = &host_.layout_read_model();
    host_services_.window_title = &window_title_;
    host_services_.clipboard = &clipboard_;
    pump_.router().set_host_services(&host_services_);
    host_.set_post_layout_hook(
        [](void* user) {
            auto* self = static_cast<TestApp*>(user);
            for (const BehaviorHook& hook : self->behavior_hooks_) {
                hook.tick(hook.component, self->clock_.now_seconds());
            }
        },
        this);
    // ADR-104 follow-up 3 (#1611): the timers of effects and `useNow` resolve with no wiring.
    if (auto provided = services_.provide<appfw::TimerHost>(timer_host_); !provided) {
        std::abort(); // a fresh kit scope cannot refuse its first service: a kit bug
    }
}

hal::MemoryClipboard& TestApp::clipboard() noexcept {
    return clipboard_;
}

bool TestApp::notify_window(app::WindowNotice notice) {
    bool ran = false;
    for (const BehaviorHook& hook : behavior_hooks_) {
        ran = hook.dispatch(hook.component, app::window_notice_binding(notice)) || ran;
        hook.refresh(hook.component);
    }
    return ran;
}

} // namespace tessera::testing

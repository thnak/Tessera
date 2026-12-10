// SPDX-License-Identifier: MIT
//
// The framework title bar of AppHost (docs/specs/window-chrome-v1.md section 8.1), split out of
// host.cpp, which is at its size budget.

#include "host_impl.hpp"

#include <utility>

namespace tessera::app {

WindowChrome* AppHost::mount_window_chrome(WindowChromeOptions options) {
    if (!impl_->chrome) {
        impl_->chrome = WindowChrome::mount(impl_->root, std::move(options));
        // The first frame must include the bar, whatever the dirty flags of the settled tree say.
        request_full_repaint();
    }
    return impl_->chrome.get();
}

WindowChrome* AppHost::window_chrome() const noexcept {
    return impl_->chrome.get();
}

void AppHost::Impl::apply_chrome_metrics(const hal::WindowMetrics& metrics) {
    if (!chrome) {
        return;
    }
    const ChromeVisualState before = chrome->state();
    chrome->apply(chrome_visual_state(metrics));
    if (chrome->state() != before) {
        loop.mark_render_dirty();
    }
}

} // namespace tessera::app

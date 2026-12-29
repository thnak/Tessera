// SPDX-License-Identifier: MIT
//
// The public `WindowHost` forwarding surface: each method reaches the private `Impl` in
// window.cpp / window_frame.cpp. Split out when the prepared-sheet constructors (issue #1251)
// pushed window.cpp past its size budget; behavior is unchanged.

#include "window_impl.hpp"

#include <stdexcept>

namespace tessera::app {

WindowHost::~WindowHost() {
    // The queue outlives the host (a shell's services do), and its wake names a source the host's
    // group frees, so a host destroyed while attached detaches first.
    if (impl_ != nullptr && impl_->attached_completions != nullptr) {
        attach_completions(nullptr);
    }
}

bool WindowHost::available() const {
    return impl_->available;
}

hal::Window* WindowHost::window() const {
    // Null while the constructor is still building `impl_`: the group's wake join reaches here
    // from register_window, which runs inside Impl's constructor.
    return impl_ != nullptr ? impl_->window.get() : nullptr;
}

hal::Platform* WindowHost::platform() const noexcept {
    return impl_ != nullptr && impl_->group != nullptr ? impl_->group->platform() : nullptr;
}

WindowFrameStats WindowHost::run(std::uint32_t max_frames) {
    return impl_->run(max_frames);
}

void WindowHost::attach_completions(runtime::CompletionQueue* completions) {
    if (!impl_->available || impl_->group == nullptr || !impl_->group->available()) {
        return;
    }
    WindowDevice& group = *impl_->group;
    // The previous queue's wake names the group's wake source, which `set_completion_wake` frees or
    // replaces: clear it first, or a later post from a worker fires into the freed source.
    if (impl_->attached_completions != nullptr) {
        impl_->attached_completions->set_wake(nullptr, nullptr);
    }
    impl_->attached_completions = completions;
    if (completions == nullptr) {
        group.set_completion_wake(nullptr);
        group.loop().set_completion_queue(nullptr);
        return;
    }
    group.loop().set_completion_queue(completions);
    group.set_completion_wake(completions);
}

ui::FocusManager& WindowHost::focus_manager() {
    return impl_->pump.router().focus_manager();
}

ui::InputRouter& WindowHost::input_router() {
    return impl_->pump.router();
}

void WindowHost::set_input_hook(InputHook hook, void* user) {
    impl_->pump.set_post_dispatch(hook, user);
}

void WindowHost::set_frame_hook(FrameHook hook, void* user) {
    impl_->frame_hook = {hook, user};
}

void WindowHost::Impl::call_frame_hook() {
    if (frame_hook.first != nullptr) {
        frame_hook.first(frame_hook.second);
    }
}

bool WindowHost::pump_once() {
    const bool presented = impl_->pump_once(true);
    if (impl_->group != nullptr) {
        impl_->group->throw_if_fonts_failed();
    }
    return presented;
}

void WindowHost::pump_live_frame() {
    impl_->live_resize_frame();
}

bool WindowHost::pump_once(const runtime::RuntimeTick& tick, bool advance_pacer) {
    if (impl_->run_state.active) {
        return impl_->run_tick(tick, advance_pacer);
    }
    return impl_->pump_once(tick, advance_pacer);
}

bool WindowHost::post_input(const ui::InputEvent& event) {
    if (!impl_->available) {
        return false;
    }
    return impl_->pump.queue().push(event);
}

void WindowHost::apply_metrics(const hal::WindowMetrics& metrics) {
    impl_->apply_metrics(metrics);
}

// The lifecycle seam (ADR-050 section 1 rule 1, AF3). The driver forwards what it already folds;
// the caller owns the sink and must clear it before the sink dies, so a hand-written main that
// installs nothing keeps today's behaviour exactly.
void WindowHost::set_lifecycle_sink(LifecycleSink* sink) {
    impl_->lifecycle_sink = sink;
}

// Full-screen (docs/specs/window-chrome-v1.md section 13, issue #232). The platform owns the
// mechanism, the bounds to restore and the resolved state; the driver's part is the one diagnostic
// a platform without the feature owes the caller, and requesting the frame that shows the new size.
void WindowHost::set_fullscreen(bool fullscreen) {
    impl_->set_fullscreen(fullscreen);
}

bool WindowHost::fullscreen() const {
    return impl_->fullscreen();
}

bool WindowHost::fullscreen_supported() const {
    return impl_->fullscreen_supported();
}

void WindowHost::set_visible(bool visible) {
    impl_->set_visible(visible);
}

bool WindowHost::visible() const {
    return impl_->visible();
}

void WindowHost::set_low_power(bool enabled) {
    if (impl_ == nullptr || impl_->host == nullptr) {
        return;
    }
    impl_->host->set_low_power(enabled);
}

void WindowHost::set_caret_active(bool active) {
    impl_->set_caret_active(active);
}

bool WindowHost::caret_visible() const {
    return impl_->caret.caret_visible();
}

const WindowFrameStats& WindowHost::stats() const {
    return impl_->stats;
}

rendering::rhi::Device* WindowHost::device() const noexcept {
    // Read through the group, never the Impl's cached view: a device-loss recovery replaces the
    // group's device object and refreshes the view, but a caller that re-reads here after the
    // recovery must see the new object, and one that cached the old pointer must not be handed a
    // dangling one by this accessor (issue #1703). A group with no device answers nullptr.
    if (impl_ == nullptr) {
        return nullptr;
    }
    if (impl_->group != nullptr) {
        return impl_->group->device_or_null();
    }
    return impl_->device;
}

const ui::assets::AssetBundle* WindowHost::image_assets() const noexcept {
    return impl_ == nullptr ? nullptr : impl_->options.image_assets;
}

rendering::rhi::Device* WindowHost::video_device() {
    rendering::rhi::Device* const current = device();
    if (current == nullptr || current->status() != rendering::rhi::DeviceStatus::Ready ||
        !impl_->group->has_presentation()) {
        return nullptr;
    }
    // False only when the device cannot sample NV12; it may still draw RGB pictures.
    (void)impl_->group->ensure_nv12_pipeline();
    return current;
}

AppHost& WindowHost::host() {
    if (impl_->host == nullptr) {
        throw std::logic_error("tessera app window: host() requires an available window");
    }
    return *impl_->host;
}

#if defined(TESSERA_VULKAN_TEST_HOOKS)
rendering::rhi::Device& WindowHost::device_for_testing() {
    return *impl_->device;
}
#endif

} // namespace tessera::app

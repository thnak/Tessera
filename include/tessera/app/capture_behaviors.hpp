// SPDX-License-Identifier: MIT

// The behavior seam of a windowless capture (behavior-hooks-v1.md section 9). A window binds a
// component's behavior hooks to its router and its committed layout (`bind_behaviors`); a capture
// has no window, so the same binding runs over a stand-in and a captured picture shows what a
// window would:
//
//   tessera::app::CaptureOptions options;
//   options.scheduler = &scheduler;
//   tessera::app::capture_behaviors(options, app); // `app` is borrowed for the capture
//   auto frame = tessera::app::capture_frame(root, sheet, options);

#pragma once

#include "tessera/app/behavior_binding.hpp"
#include "tessera/app/host.hpp"
#include "tessera/app/window_capture.hpp"
#include "tessera/ui/input/key_bindings.hpp"
#include "tessera/ui/layout/layout_read_model.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"

#include <memory>
#include <span>
#include <utility>

namespace tessera::app {

// The host shape `HostBehaviorBinding` needs, over a capture's AppHost. No input reaches a capture,
// so the input hook is accepted and never called. Services that belong to a window (title,
// clipboard, dialogs, a content device) are absent, and a behavior treats them as unavailable.
class CaptureBehaviorHost {
public:
    using FrameTickHook = void (*)(void*, double);

    explicit CaptureBehaviorHost(AppHost& host)
        : host_(host) {}

    [[nodiscard]] AppHost& host() {
        return host_;
    }
    [[nodiscard]] ui::InputRouter& input_router() {
        return router_;
    }
    void set_input_hook(void (* /*hook*/)(void*, ui::InputRouter&, std::span<const ui::BindingId>),
                        void* /*user*/) {}
    void set_frame_tick_hook(FrameTickHook hook, void* user) {
        frame_tick_ = {hook, user};
    }
    [[nodiscard]] const ui::layout::LayoutReadModel& layout_read_model() const {
        return host_.layout_read_model();
    }
    void set_post_layout_hook(void (*hook)(void*), void* user) {
        host_.set_post_layout_hook(hook, user);
    }
    void frame_tick(double now_s) {
        if (frame_tick_.first != nullptr) {
            frame_tick_.first(frame_tick_.second, now_s);
        }
    }

private:
    AppHost& host_;
    ui::InputRouter router_;
    std::pair<FrameTickHook, void*> frame_tick_{};
};

// One component's behaviors over one capture host.
template<class Component> class CaptureBehaviorBinding final : public CaptureBinding {
public:
    CaptureBehaviorBinding(AppHost& app_host, Component& component)
        : host_(app_host),
          binding_(host_, component) {}

    void frame_tick(double now_s) override {
        host_.frame_tick(now_s);
    }

private:
    CaptureBehaviorHost host_; // outlives the binding over it
    HostBehaviorBinding<Component, CaptureBehaviorHost> binding_;
};

// Makes a capture with `options` bind `component`'s behaviors. `component` is borrowed until the
// capture returns, and must already be built by the time the capture's `configure_host` returns.
template<class Component> void capture_behaviors(CaptureOptions& options, Component& component) {
    options.bind_behaviors = [&component](AppHost& host) -> std::unique_ptr<CaptureBinding> {
        return std::make_unique<CaptureBehaviorBinding<Component>>(host, component);
    };
}

} // namespace tessera::app

// SPDX-License-Identifier: MIT

// The host-neutral half of the behavior seam (issues #1183, #1200, behavior-hooks-v1.md section 9).
//
// A generated component that uses a behavior hook (`usePressFeedback`, `useHotkeys`, ...) is inert
// until its owner attaches it to the input router, refreshes it after every input dispatch and
// detaches it before the tree goes away. `HostBehaviorBinding` is that whole protocol in one RAII
// object, so a host cannot forget a step. It works with any host that exposes
//
//   ui::InputRouter& input_router();
//   void set_input_hook(void (*)(void*, ui::InputRouter&, std::span<const ui::BindingId>), void*);
//
// which is `WindowHost` (native, see `behavior_host.hpp`) and the Wasm `WebAppDriver`. It attaches
// the component (and every child, through `behavior_forward.hpp`), installs the host's input hook
// so each pump refreshes the outputs and runs the `useHotkeys` callbacks of the accelerators that
// fired, and on destruction clears the hook and detaches. Declare it after the component and the
// host so it is destroyed first.

#pragma once

#include "tessera/app/window_notice.hpp"
#include "tessera/ui/assets/asset_bundle.hpp"
#include "tessera/ui/behavior/behavior.hpp"
#include "tessera/ui/behavior/content_host.hpp"
#include "tessera/ui/behavior/deadline_table.hpp"
#include "tessera/ui/behavior/menu_aim_arbiter.hpp"
#include "tessera/ui/behavior/window_event.hpp"
#include "tessera/ui/behavior/window_title.hpp"
#include "tessera/ui/input/key_bindings.hpp"
#include "tessera/ui/media/media_host.hpp"
#include "tessera/ui/scene/behavior_forward.hpp"
#include "tessera/ui/scene/input_dispatch.hpp"

#include <cstdint>
#include <memory>
#include <span>
#include <string>
#include <string_view>

namespace tessera::app {

// The title seam over a host that has `title()` and `set_title(std::string_view)` (`WindowHost`).
template<class Host> class HostTitleSink final : public ui::behavior::WindowTitleSink {
public:
    explicit HostTitleSink(Host& host)
        : host_(&host) {}

    [[nodiscard]] std::string title() const override {
        return host_->title();
    }
    void set_title(std::string_view title) override {
        host_->set_title(title);
    }

private:
    Host* host_;
};

// Host services a behavior reads are optional capabilities of the host, detected here so the Wasm
// `WebAppDriver` (no window title, no clipboard) keeps using this binding: a host
// without one leaves that `Services` field null and the behavior treats it as unavailable.
template<class Component, class Host> class HostBehaviorBinding {
public:
    // `media` is what the scene's `Video` and `AudioPlayer` nodes play through (`WindowMedia`);
    // it must outlive this binding.
    HostBehaviorBinding(Host& host, Component& component, ui::media::MediaHost* media = nullptr)
        : host_(&host),
          component_(&component) {
        services_.media = media;
        if constexpr (requires { host.layout_read_model(); }) {
            services_.layout = &host.layout_read_model();
        }
        // A host that owns a clipboard (`useClipboardRead`, `useClipboard`) offers it the same way.
        if constexpr (requires { host.clipboard(); }) {
            services_.clipboard = &host.clipboard();
        }
        // The queue `useAnnounce` and drag and drop speak through; the window drains it.
        if constexpr (requires { host.announcements(); }) {
            services_.announcements = &host.announcements();
        }
        if constexpr (requires(std::string_view text) {
                          host.set_title(text);
                          host.title();
                      }) {
            title_sink_ = std::make_unique<HostTitleSink<Host>>(host);
            services_.window_title = title_sink_.get();
        }
        // Behavior deadlines (#1890): the sink records each behavior's absolute wake instant in a
        // fixed table, and the host queries the minimum to shorten its idle park. Sibling aim
        // coordination lives here too, one table per bound component tree.
        services_.deadline = {&ui::behavior::DeadlineTable::request_from_sink, &deadlines_};
        services_.menu_aim = &arbiter_;
        // What a `Lottie` element paints through, on a host that can lend a paint slot and a
        // device.
        if constexpr (requires(ui::paint::NodePaintHook& hook) {
                          host.host().add_node_paint_hook(hook);
                          host.device();
                          host.image_assets();
                          host.content_executor();
                          host.content_ready();
                      }) {
            content_ = content_host_of(host);
            services_.content = &content_;
        }
        // The window's file dialogs (`useFileDialog`), and the way their answers come back.
        if constexpr (requires { host.file_dialogs(); }) {
            services_.file_dialogs = &host.file_dialogs();
        }
        services_.dispatch = {&HostBehaviorBinding::on_dispatch, this};
        // Services go to the router before the attach: the generated attach reads them from it.
        host.input_router().set_host_services(&services_);
        // The root focus lend: a component whose only focus need is its own (no behavior seam
        // forwarding from a parent) still acts through the router's FocusManager. The attach
        // pass lends descendants the same way; this covers the root itself.
        if constexpr (requires {
                          component.set_focus_manager(&host.input_router().focus_manager());
                      }) {
            component.set_focus_manager(&host.input_router().focus_manager());
        }
        ui::attach_behaviors_of(component, host.input_router());
        // `onSizeChange` is delivered by the window's observer set, which a component joins here;
        // without this a library component that measures itself would never hear its size.
        if constexpr (requires {
                          component.attach_layout_observers(host.host().layout_observers());
                      }) {
            component.attach_layout_observers(host.host().layout_observers());
        }
        host.set_input_hook(&HostBehaviorBinding::on_input, this);
        host.set_frame_tick_hook(&HostBehaviorBinding::on_frame_tick, this);
        // A host that can park on a deadline (#1890) asks for the earliest behavior deadline; a
        // host without the capability (the Wasm driver) still records it and leaves the wake to
        // its own frame cadence.
        if constexpr (requires { host.set_behavior_deadline_hook(nullptr, nullptr); }) {
            host.set_behavior_deadline_hook(&HostBehaviorBinding::on_deadline_query, this);
        }
        // `useWindowEvent`: a resize, focus or blur reaches the component as a dispatch with the
        // reserved binding id of that event (`window_event_binding`), once per driver iteration.
        if constexpr (requires {
                          host.set_window_notice_hook(&HostBehaviorBinding::on_notice, this);
                      }) {
            host.set_window_notice_hook(&HostBehaviorBinding::on_notice, this);
        }
        // A behavior that reads the layout re-reads it right after the layout is final, so a size
        // reaches the next frame even when nothing else would have woken the app.
        if constexpr (requires {
                          host.set_post_layout_hook(&HostBehaviorBinding::on_post_layout, this);
                      }) {
            host.set_post_layout_hook(&HostBehaviorBinding::on_post_layout, this);
        }
    }

    ~HostBehaviorBinding() {
        host_->set_input_hook(nullptr, nullptr);
        host_->set_frame_tick_hook(nullptr, nullptr);
        if constexpr (requires { host_->set_behavior_deadline_hook(nullptr, nullptr); }) {
            host_->set_behavior_deadline_hook(nullptr, nullptr);
        }
        if constexpr (requires { host_->set_window_notice_hook(nullptr, nullptr); }) {
            host_->set_window_notice_hook(nullptr, nullptr);
        }
        if constexpr (requires { host_->set_post_layout_hook(nullptr, nullptr); }) {
            host_->set_post_layout_hook(nullptr, nullptr);
        }
        ui::detach_behaviors_of(*component_);
        if constexpr (requires {
                          component_->detach_layout_observers(host_->host().layout_observers());
                      }) {
            component_->detach_layout_observers(host_->host().layout_observers());
        }
        // The root lend ends here too (the attach pass already cleared descendants).
        if constexpr (requires { component_->set_focus_manager(nullptr); }) {
            component_->set_focus_manager(nullptr);
        }
        host_->input_router().set_host_services(nullptr);
        deadlines_.clear();
    }

    // The app's own step after each input batch, run once the behaviors have handled it. The host
    // has one input hook and this binding holds it, so an app composes with it here (#1238).
    void set_after_input(void (*hook)(void*), void* user) {
        after_input_ = hook;
        after_input_user_ = user;
    }

    HostBehaviorBinding(const HostBehaviorBinding&) = delete;
    HostBehaviorBinding& operator=(const HostBehaviorBinding&) = delete;
    HostBehaviorBinding(HostBehaviorBinding&&) = delete;
    HostBehaviorBinding& operator=(HostBehaviorBinding&&) = delete;

private:
    static ui::behavior::ContentHost content_host_of(Host& host) {
        ui::behavior::ContentHost content;
        content.context = &host;
        content.add_paint_hook = [](void* context, ui::paint::NodePaintHook& hook) {
            return static_cast<Host*>(context)->host().add_node_paint_hook(hook);
        };
        content.remove_paint_hook = [](void* context, ui::paint::NodePaintHook& hook) {
            (void)static_cast<Host*>(context)->host().remove_node_paint_hook(hook);
        };
        content.device = [](void* context) -> rendering::rhi::Device* {
            return static_cast<Host*>(context)->device();
        };
        content.asset = [](void* context, std::string_view name) -> std::span<const std::byte> {
            const ui::assets::AssetBundle* bundle = static_cast<Host*>(context)->image_assets();
            if (bundle == nullptr) {
                return {};
            }
            const auto found = bundle->find(name);
            return found ? std::span<const std::byte>(found->bytes) : std::span<const std::byte>{};
        };
        content.reduced_motion = [](void* context) {
            return static_cast<Host*>(context)->host().reduced_motion();
        };
        content.root = [](void* context) -> const ui::Node* {
            return &static_cast<Host*>(context)->host().root_node();
        };
        content.executor = [](void* context) -> runtime::IoTaskExecutor* {
            return static_cast<Host*>(context)->content_executor();
        };
        content.content_ready = [](void* context) {
            static_cast<Host*>(context)->content_ready();
        };
        return content;
    }

    static void on_input(void* user, ui::InputRouter& /*router*/,
                         std::span<const ui::BindingId> fired) {
        on_dispatch(user, fired);
    }

    static void on_dispatch(void* user, std::span<const ui::BindingId> fired) {
        auto& self = *static_cast<HostBehaviorBinding*>(user);
        // Callbacks first, in dispatch order, then one refresh: a handler may change state that an
        // option reads, and the refresh recomputes the outputs from the scene's final state.
        for (const ui::BindingId id : fired) {
            (void)ui::dispatch_behavior_accelerator_of(*self.component_, id);
        }
        ui::refresh_behaviors_of(*self.component_);
        if (self.after_input_ != nullptr) {
            self.after_input_(self.after_input_user_);
        }
    }

    // Called by the host once per frame with its runtime clock (issue #1376): a behavior whose
    // output expires (a Toast timer, the clipboard "Copied" reset) advances here. No-op for a
    // component whose behaviors have no deadline.
    static void on_frame_tick(void* user, double now_s) {
        auto& self = *static_cast<HostBehaviorBinding*>(user);
        self.last_now_s_ = now_s;
        if (self.services_.media != nullptr) {
            self.services_.media->begin_tick();
        }
        ui::tick_behaviors_of(*self.component_, now_s);
    }

    static void on_notice(void* user, WindowNotice notice) {
        auto& self = *static_cast<HostBehaviorBinding*>(user);
        // The handler may change state an option reads, so refresh once after it, as on input.
        if (ui::dispatch_behavior_accelerator_of(*self.component_, window_notice_binding(notice))) {
            ui::refresh_behaviors_of(*self.component_);
        }
    }

    // After the frame's layout (`AppHost::set_post_layout_hook`): the clock is the frame's.
    static void on_post_layout(void* user) {
        auto& self = *static_cast<HostBehaviorBinding*>(user);
        ui::tick_behaviors_of(*self.component_, self.last_now_s_);
    }

    static double on_deadline_query(void* user) {
        const auto& self = *static_cast<HostBehaviorBinding*>(user);
        // A provider's wake from a decode thread is due at once.
        return self.services_.media != nullptr && self.services_.media->wake_pending()
                   ? self.last_now_s_
                   : self.deadlines_.next_deadline_s();
    }

    Host* host_;
    Component* component_;
    ui::behavior::Services services_;
    ui::behavior::ContentHost content_;
    std::unique_ptr<ui::behavior::WindowTitleSink> title_sink_;
    ui::behavior::DeadlineTable deadlines_;
    ui::behavior::MenuAimArbiter arbiter_;
    double last_now_s_ = 0.0;
    void (*after_input_)(void*) = nullptr;
    void* after_input_user_ = nullptr;
};

} // namespace tessera::app

// SPDX-License-Identifier: MIT
//
// What `TestApp` shares with a window host (#1527, docs/specs/dom-substitutes-v1.md section 9): the
// services a behavior reads and the window notices. Its own file keeps test_app.cpp inside its size
// budget.

#include "tessera/testing/test_app.hpp"

#include <cstdlib>
#include <utility>

namespace tessera::testing {

runtime::ManualClock& TestApp::clock() noexcept {
    return clock_;
}
runtime::CompletionQueue& TestApp::completions() noexcept {
    return completions_;
}
runtime::ManualIoExecutor& TestApp::executor() noexcept {
    return executor_;
}
runtime::TimerQueue& TestApp::timers() noexcept {
    return timers_;
}
appfw::TaskScope& TestApp::async_scope() noexcept {
    return async_scope_;
}
appfw::AsyncEffectHost& TestApp::async_effect_host() noexcept {
    return async_effect_host_;
}

// The layout read model, a window title and a clipboard, handed to every behavior through the
// router at attach time; a behavior that reads the layout re-reads it right after each frame's
// layout, as in a window.
void TestApp::tick_behavior_hooks() {
    // A drag holding at a scroll edge moves with no input, as the window driver's pump does.
    if (pump_.router().drag().dragging()) {
        (void)pump_.pump(root_, loop_);
    }
    for (const BehaviorHook& hook : behavior_hooks_) {
        hook.tick(hook.component, clock_.now_seconds());
    }
}

void TestApp::install_host_services() {
    host_services_.layout = &host_.layout_read_model();
    host_services_.window_title = &window_title_;
    host_services_.clipboard = &clipboard_;
    host_services_.deadline = {&ui::behavior::DeadlineTable::request_from_sink, &deadlines_};
    host_services_.menu_aim = &menu_aim_arbiter_;
    host_services_.file_dialogs = &file_dialogs_;
    host_services_.dispatch = {[](void* user, std::span<const std::uint32_t> fired) {
                                   for (const BehaviorHook& hook :
                                        static_cast<TestApp*>(user)->behavior_hooks_) {
                                       for (const std::uint32_t id : fired) {
                                           (void)hook.dispatch(hook.component, id);
                                       }
                                       hook.refresh(hook.component);
                                   }
                               },
                               this};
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
    // Issue #1524: the async effect host resolves with no wiring too; it shares the app's clock,
    // timer queue and completion queue.
    if (auto provided = services_.provide<appfw::AsyncEffectHost>(async_effect_host_); !provided) {
        std::abort(); // a fresh kit scope cannot refuse its second service: a kit bug
    }
    if (auto provided = services_.provide<appfw::ViewTransitionHost>(view_transition_host_);
        !provided) {
        std::abort(); // a fresh kit scope cannot refuse its third service: a kit bug
    }
}

void TestApp::drag_files(float x, float y) {
    ui::InputEvent event;
    event.type = ui::InputEventType::FileDragMove;
    event.x = x;
    event.y = y;
    send(event);
}

void TestApp::leave_files() {
    ui::InputEvent event;
    event.type = ui::InputEventType::FileDragLeave;
    send(event);
}

void TestApp::drop_files(float x, float y, std::span<const std::string> paths) {
    ui::FileList files;
    for (const std::string& path : paths) {
        ui::add_dropped_path(files, path);
    }
    ui::InputEvent event;
    event.type = ui::InputEventType::FileDrop;
    event.x = x;
    event.y = y;
    event.device_id = pump_.queue().stage_files(std::move(files));
    send(event);
}

FakeFileDialogs& TestApp::file_dialogs() noexcept {
    return file_dialogs_;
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

// SPDX-License-Identifier: MIT
//
// The host services a behavior reads through `WindowHost` (#1527, docs/specs/dom-substitutes-v1.md
// section 9): the window title, the layout read model, the post-layout hook and the window notices.
// Their own file keeps window.cpp inside its size budget.

#include "window_impl.hpp"

namespace tessera::app {

ui::accessibility::AnnouncementQueue& WindowHost::announcements() {
    return impl_->announcements;
}

const appfw::ServiceContext& WindowHost::services() const {
    return impl_->services;
}

ActivityRegistry& WindowHost::activity_registry() {
    return impl_->group->activity_registry();
}

const ActivityRegistry& WindowHost::activity_registry() const {
    return impl_->group->activity_registry();
}

std::string WindowHost::title() const {
    return impl_->options.title;
}

void WindowHost::set_title(std::string_view title) {
    impl_->options.title.assign(title);
    if (impl_->window) {
        impl_->window->set_title(title);
    }
    if (impl_->host && impl_->host->window_chrome() != nullptr) {
        impl_->host->window_chrome()->set_title(title);
    }
}

const ui::layout::LayoutReadModel& WindowHost::layout_read_model() const {
    return impl_->host->layout_read_model();
}

void WindowHost::set_post_layout_hook(PostLayoutHook hook, void* user) {
    impl_->host->set_post_layout_hook(hook, user);
}

void WindowHost::set_window_notice_hook(WindowNoticeHook hook, void* user) {
    impl_->notices.set_hook(hook, user);
}

} // namespace tessera::app

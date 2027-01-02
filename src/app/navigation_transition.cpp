// SPDX-License-Identifier: MIT

#include "tessera/app/host.hpp"
#include "tessera/app/navigation_transition.hpp"

#include <utility>

namespace tessera::app {

NavViewTransitionBridge::NavViewTransitionBridge(AppHost& host,
                                                 ui::animation::ViewTransitionSpec spec)
    : host_(&host),
      spec_(std::move(spec)) {}

NavViewTransitionBridge::~NavViewTransitionBridge() = default;

void NavViewTransitionBridge::install(appfw::NavController& controller) {
    controller.set_transition_hook(&hook, this);
}

void NavViewTransitionBridge::uninstall(appfw::NavController& controller) {
    controller.set_transition_hook(nullptr, nullptr);
}

void NavViewTransitionBridge::hook(void* context, const appfw::NavEntry* from,
                                   const appfw::NavEntry& to, appfw::NavTransitionKind kind,
                                   bool shared_elements) {
    if (context != nullptr) {
        static_cast<NavViewTransitionBridge*>(context)->on_transition(from, to, kind,
                                                                      shared_elements);
    }
}

void NavViewTransitionBridge::on_transition(const appfw::NavEntry* from, const appfw::NavEntry& to,
                                            appfw::NavTransitionKind kind, bool shared_elements) {
    if (host_ == nullptr) {
        return;
    }
    ui::animation::ViewTransitionSpec spec = spec_;
    spec.shared_elements = shared_elements;
    spec.reverse = kind == appfw::NavTransitionKind::Pop;
    ++starts_;
    last_shared_elements_ = shared_elements;
    last_kind_ = kind;
    last_from_route_ = from != nullptr ? from->route_id : std::string{};
    last_to_route_ = to.route_id;
    // The route observable already scheduled the component updates through the window scheduler;
    // the host's pipeline tick flushes them after the old capture and before the new capture.
    (void)host_->start_view_transition([] {}, spec);
}

} // namespace tessera::app
